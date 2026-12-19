#!/usr/bin/env python3
"""Replay a recorded session without a window, frame by frame, and write down
part of the game's memory after every frame (for speeds and dropped frames).

  tools/eote_trace.py BUILD LABEL RECORDING [WIDTH] [picture]     (WIDTH 398 = 16:9)

"picture" also keeps the scroll table (one entry a line), sprites and colours.

Uses the development build's inspection port on this computer only. Works on
copies of the save and settings. Result: userdata/measure/LABEL/trace.bin
Each record: frame (u32), time for the frame in microseconds (u32), then the
memory blocks listed in BLOCKS, little-endian numbers, game bytes as they are.
"""
import glob, json, os, re, shutil, socket, struct, subprocess, sys, time

BLOCKS = [(0x1400, 0x400), (0x1800, 0x400), (0xD000, 0x80), (0xF600, 0x200)]
PICTURE = [(0xCC00, 0x380), (0xA800, 0x200), (0xF800, 0x280), (0xFB00, 0x100)]


def main():
    global BLOCKS
    if sys.argv[-1] == 'picture':
        sys.argv.pop()
        BLOCKS = BLOCKS + PICTURE
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    build, label, rec = sys.argv[1:4]
    width = sys.argv[4] if len(sys.argv) == 5 else '398'
    os.chdir(os.path.join(os.path.dirname(os.path.realpath(__file__)), '..'))
    out = os.path.join('userdata/measure', label)
    os.makedirs(out, exist_ok=True)
    with open(rec) as f:
        frames = max(int(l.split()[1]) for l in f if l.startswith('I ')) + 1
    shutil.copyfile(rec + '.sav', out + '/run.brm')
    section = ''
    with open(rec + '.config.ini') as f, open(out + '/run.ini', 'w') as g:
        for line in f:
            if line.startswith('['):
                section = line.strip()
            if section == '[mods.diagnostics]' and line.startswith('enabled'):
                line = 'enabled = 0\n'
            g.write(line)
    cmd = [build + '/runtime/SonicCD', '--headless', '--frames', str(frames), '--replay', rec,
           '--bios', 'SonicCD/Sega CD (U) - Model 1 v1.10 (1992).bin',
           '--disc', sorted(glob.glob('build/owned-inputs/owned-*.sgcd'))[0],
           '--backup', out + '/run.brm', '--settings', out + '/run.ini',
           '--debug-port', '0', '--start-paused']
    if int(width) > 320:
        cmd += ['--view-width', width]
    env = dict(os.environ, LNG_TEST_HIDDEN='1', LNG_SCRIPT='wait:10;wait-ready;play')
    if os.path.exists(rec + '.rules'):          # what the recording was made with
        for line in open(rec + '.rules'):
            name, _, value = line.strip().partition('=')
            if name.startswith('EOTE_') and not env.get(name):
                env[name] = value
    logname = out + '/run.log'
    log = open(logname, 'w')
    game = subprocess.Popen(cmd, env=env, stdout=log, stderr=subprocess.STDOUT)
    try:
        port = None
        for _ in range(600):
            found = re.search(r'QA control listening on 127\.0\.0\.1:(\d+)', open(logname, errors='replace').read())
            if found:
                port = int(found.group(1))
                break
            if game.poll() is not None:
                sys.exit('The game ended early; see ' + logname)
            time.sleep(0.1)
        if not port:
            sys.exit('The inspection port did not open; see ' + logname)
        s = socket.create_connection(('127.0.0.1', port), 10)
        s.settimeout(60)
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        buffer = b''

        def line():
            # Acknowledge at once, or small answers wait 40 ms for each other.
            nonlocal buffer
            while b'\n' not in buffer:
                if hasattr(socket, 'TCP_QUICKACK'):
                    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_QUICKACK, 1)
                part = s.recv(65536)
                if not part:
                    raise RuntimeError('the game closed the connection')
                buffer += part
            first, buffer = buffer.split(b'\n', 1)
            return first

        def ask(*lines):
            s.sendall(('\n'.join(lines) + '\n').encode())
            result = []
            for _ in lines:
                a = json.loads(line())
                if not a.get('ok'):
                    raise RuntimeError(a)
                result.append(a)
            return result

        reads = ['read ram %d %d' % b for b in BLOCKS]
        with open(out + '/trace.bin', 'wb') as f:
            f.write(b'EOTETR01' + struct.pack('<I', len(BLOCKS)) + b''.join(struct.pack('<II', *b) for b in BLOCKS))
            for n in range(1, frames):      # the last frame would close the game
                ask('step 1')
                t = time.perf_counter()
                while True:
                    a = ask('status', *reads)
                    if a[0]['frames'] >= n:
                        break
                us = int((time.perf_counter() - t) * 1e6)
                f.write(struct.pack('<II', a[0]['frames'], us) + b''.join(bytes.fromhex(x['data']) for x in a[1:]))
                if n % 1000 == 0:
                    print('frame', n, 'of', frames, flush=True)
        ask('step 1')
        game.wait(60)
    finally:
        if game.poll() is None:
            game.kill()
        log.close()
    text = open(logname, errors='replace').read()
    total = {c: int(a) + int(b) for c, a, b in
             re.findall(r'CPU (main|sub)68000 native=(\d+) interpreted=(\d+)', text)}
    print('Finished: frames', frames, 'instructions main', total.get('main'), 'sub', total.get('sub'))


main()

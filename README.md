# Sonic CD: Easy on the Eyes

A fork of **[mstan's SonicCDRecomp](https://github.com/mstan/SonicCDRecomp)**, which runs the
original Sega CD **Sonic CD** as native code on your PC. This fork adds **240 pictures a
second**, **save states**, **music that never stops to loop**, **fixes for the widescreen
view** and a few options for tired eyes.

**Bring your own game.** You need your own Sonic CD (USA) disc image and your own Sega CD
BIOS. Nothing from the game is included here.

<table>
  <tr>
    <td width="50%"><img src="docs/screenshots/eote-tidal-tempest-2-wide.png" width="440" alt="Sonic under water in Tidal Tempest act 2, filling a 16:9 picture, with air bubbles and rings"><br><strong>All of Tidal Tempest in widescreen</strong><br>Act 2 and the boss used to stay in 4:3.</td>
    <td width="50%"><img src="docs/screenshots/eote-palmtree-panic-wide.png" width="440" alt="Sonic at the foot of a big ramp in Palmtree Panic, in 16:9"><br><strong>Smooth at your display's rate</strong><br>Ground, background, Sonic, rings and enemies.</td>
  </tr>
</table>

## Please take it further!

I started this because motion blur on LED monitors strains my eyes, and I wanted to know
whether Sonic could be made comfortable on one. He is simply too fast for my eyes on that
kind of screen, so **I am not developing this any further.** But everything below works, a
lot of care went into it, and I don't want it to sit in a drawer.

**Build it, play it, fork it, take any part of it into your own project.** You don't need to
ask. The [licence](#licence-and-credits) is the same as mstan's: free for everyone, not for
sale. [Ideas for what could come next](#what-could-come-next) are at the end.

## What this fork adds

### 240 pictures a second
The game still runs at its original 60 steps a second. Between two steps, the graphics card
draws pictures in between, at your display's own rate. Everything glides: the ground, each
strip of the background at its own speed, Sonic, rings and enemies. The score stays still.

Every game frame is taken apart into layers, put back together and **compared with the game's
own picture, pixel by pixel.** If they ever differ too much, you see the original instead.
In my longest measured session on a 240 Hz monitor, 55,325 pictures went out and 6 were skipped.

### Music that loops without a gap
Zone songs on the disc fade out, and then you hear a few quiet seconds while the drive goes
back to the start. Here a song never reaches its fade. At a chosen spot it crosses over, in
about a tenth of a second, into an earlier spot where the music is the same, and simply goes
on. All 23 zone songs (CD tracks 3 to 25) have their own loop point, found by measurement and
checked by ear. The disc itself is never changed.

### Save states
Nine slots with date and time, saved with **F5** or from the menu. Loading one keeps an **undo**
slot, so a wrong press costs you nothing. Picture, music and sound go on exactly where they
were. In-game saves are never touched.

### Widescreen fixes
- **Tidal Tempest can be finished again.** In 16:9, the switch that opens a door in act 1 was
  missing, and so were most **air bubbles**. They were created early for the wide view, decided
  they were too far away, and deleted themselves.
- **Amy no longer scrambles the title card** of Collision Chaos 1. She was created too early,
  and her picture overwrote the letters.
- **All of Tidal Tempest is wide**, with the water line and the ripple.
- **No more sudden 4:3 moments** in levels that use certain blocks (15 level files do).
- In 16:9, objects now appear and disappear exactly as in the original game.

### Full speed
- **No more slowdown.** With Processor set to Fast, the game's main processor does four times the
  work in the same time, in the levels only. The game doesn't run faster; it just stops
  skipping frames. In two sessions: 91 lost frames in 9,312 steps before, 3 in 13,780 after.
- **Special stages run at full speed**, instead of crawling on the slow path.

### Comfort options
All in the menu (**F1**), all optional:

| Option | What it does |
|---|---|
| **Smooth motion** | The pictures in between. On by default |
| **Processor** | Original or Fast. Fast by default |
| **Music loop** | Original or Smooth. Smooth by default |
| **Ramp background** | Calm stops the sky from rushing by on the 3D ramp of the first level. Calm by default |
| **Speed softening** | The faster Sonic runs, the calmer the ground. Off by default |
| **Still softening** | A very light softness while the camera rests, so starting and stopping is less abrupt. Off by default |

**Speed softening** comes in two kinds. *Blur* smears the pattern. *Paler* keeps every edge
sharp and only lowers the contrast. A light setting was easier on my eyes, but the picture looks
softer, so it is a matter of taste. If you make games or tools for people with sensitive eyes,
the idea may be worth borrowing. Sonic, rings, enemies and the score always
stay sharp.

<img src="docs/screenshots/eote-speed-softening.png" width="800" alt="The same wall three times. Off: sharp triangles with strong contrast. Blur: the triangles are smeared. Paler: sharp triangles with weak contrast">

*An illustration, made a little stronger than in the game.*

## Build it

There is no ready-made download, so you build it once yourself. I have only built and tested it
on **Linux** (x86_64). Windows may need small changes.

You need Python 3.10 or newer, CMake 3.24 or newer, Ninja, a C/C++ compiler, pkg-config and the
SDL2 development package. Your disc and BIOS must be the
[supported versions](docs/INPUTS.md): Sonic CD (USA), and the US Sega CD BIOS Model 1 v1.10.

```sh
git clone --recursive https://github.com/gabbycat4/SonicCDRecomp-EasyOnTheEyes.git
cd SonicCDRecomp-EasyOnTheEyes

# Puts this fork's changes into the engine. Needed once, before the first build.
tools/eote_patches.sh

python external/segacdrecomp/external/segagenesisrecomp/tools/build_title.py \
  --title . --rom "/path/to/Sonic CD (USA).cue" --input "BIOS=/path/to/bios.bin" \
  --build-dir build/quick --cache-dir build/cache --profile quick --jobs 8
```

The first build took about 10 minutes and 1.3 GB on my PC. Then start the game, choose your BIOS
and disc, and press **Play**:

```sh
build/quick/runtime/SonicCD
```

After the patches, git shows `external/segacdrecomp` and `external/recomp-ui` as modified. That
is normal.

## Controls

| Action | Keyboard | Controller |
|---|---|---|
| Move | Arrow keys | D-pad / left stick |
| A / B / C | Z / X / C | X / A / B |
| Start | Enter | Start |
| Menu | F1 / Esc | Back |
| Save state | F5 | in the menu |
| Pause | P | open the menu |

## Good to know

- **Smooth motion needs** a display of 70 Hz or more, the widescreen view, linear filtering off
  and internal resolution at 1x. Otherwise you simply see the game's own pictures.
- It shows everything **one game frame later** (about 17 ms). I didn't notice it.
- Title screens, movies and special stages have no pictures in between.
- **I played Palmtree Panic, Collision Chaos and Tidal Tempest.** The later zones have not been
  tested with these changes. They may also run slowly the first time (see below).
- **Wider than 16:9** (21:9, 32:9) still creates objects early, so Amy's title card problem can
  come back there.
- Very fast running will still blur on a monitor that stays lit. No software can change that.

## For developers

| Where | What |
|---|---|
| `game/eote_layers.c` | Takes a frame apart into layers, checks it, finds the movement of every part |
| `game/eote_pictures.c` | Draws the pictures in between and still softening |
| `game/eote_soften.c` | Blur and Paler |
| `game/eote_music_loop.c` | Music loops and the table of loop points |
| `game/eote_state.c`, `eote_slots.c` | Save states and slots |
| `game/eote_processor.c` | The faster processor and the count of lost frames |
| `game/eote_menu.c` | The rows in the F1 menu |
| `game/sonic_cd_view.c`, `sonic_cd_world.c`, `sonic_cd_widescreen.c` | The widescreen fixes, in mstan's files |
| `patches/` | Changes to the engine and the menu |

**Slow spots in later zones.** Code the builder doesn't know yet runs on a slow path. To fix
that, play a zone, then feed the log back and rebuild:

```sh
build/quick/runtime/SonicCD > my-session.log 2>&1
python external/segacdrecomp/tools/segacd/fold_seeds.py --native build/native \
  --seeds tools/segacd/sonic_cd_native_seeds.json my-session.log
```

The `tools/eote_*.sh` scripts are my own test helpers: they record a session, replay it without a
window and check every picture. They expect my folder and file names, so look at the paths at the
top of each one before you use them.

## What could come next

- Testing the later zones: Quartz Quadrant, Wacky Workbench, Stardust Speedway, Metallic Madness
- Camera that moves further away at high speed, which shortens the blur
- Smooth loops for the remaining songs, and a TV mode for plasma and CRT screens
- Smoother special stages
- Ready-made downloads, and a Windows build

The widescreen fixes don't depend on anything else here, so they could go into the original
project too.

## Licence and credits

- **[mstan (Matthew Stanley)](https://github.com/mstan)** made SonicCDRecomp, the Sega CD engine
  [segacdrecomp](https://github.com/mstan/segacdrecomp), the widescreen view and the fast loading.
  This fork would not exist without his work. Please support the
  [original project](https://github.com/mstan/SonicCDRecomp).
- The menu comes from [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui).
- The additions in this fork were built by gabbycat4 with Claude (Anthropic).

The code is under the [PolyForm Noncommercial License 1.0.0](LICENSE), with mstan's
[additional permissions](PERMISSIONS.md) for voluntary donations. My additions are under the
same terms. Keep these files and the [third-party notices](THIRD-PARTY-LICENSES.md) when you
share it.

This is an unofficial fan project. Sonic CD and its characters belong to SEGA. The licence gives
no rights to the game, its music or the BIOS.

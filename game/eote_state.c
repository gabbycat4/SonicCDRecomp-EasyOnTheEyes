/* Save states ("Easy on the Eyes" fork), from VayRecomp's vay_state.c.
 *
 * The machine is copied whole: SegaCDMachine has every device, both 68000
 * contexts, the Z80, the VDP and the Genesis bus. Host pointers, native code
 * bookkeeping and derived caches are listed ONCE in host_fields(): a capture
 * zeroes them in the copy (a state holds no pointers, no BIOS and no backup
 * RAM), a restore puts the live values back. Both 68000s and the Z80 are kept
 * as registers with a program counter, and a state is taken between two
 * frames, so nothing in it says where the PC program was: a state survives a
 * new build as long as the layout below is the same.
 *
 * THE RULE: whoever changes the engine or this file so that a saved field
 * MEANS something else must raise STATE_FORMAT, even when no size changed.
 * The static asserts stop the build when a struct changes its size: then
 * re-check host_fields() and raise STATE_FORMAT too. */
#define _GNU_SOURCE
#include "eote_state.h"
#include "audio.h"
#include "audio/ym2612.h"
#include "audio/sn76489.h"
#include "audio_mix.h"
#include "video/genesis_vdp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL2/SDL.h>

extern uint8_t g_ram[0x10000];
extern unsigned long g_snd_frame;
extern unsigned g_snd_pcz;
extern uint32_t g_audio_cycle_counter, g_68k_stamp_rebase;

enum { STATE_FORMAT = 1 };
/* Engine layout (segacdrecomp 685f685, x86_64 Linux). See THE RULE above. */
_Static_assert(sizeof(SegaCDMachine) == 2092376, "SegaCDMachine changed: re-check host_fields()");
_Static_assert(sizeof(SegaCD) == 1014536, "SegaCD changed: re-check host_fields()");
_Static_assert(sizeof(SegaCDCoordinator) == 479192, "SegaCDCoordinator changed: re-check host_fields()");
_Static_assert(sizeof(SegaCDZ80) == 16568, "SegaCDZ80 changed: re-check host_fields()");
_Static_assert(sizeof(GenesisBus) == 24672, "GenesisBus changed: re-check host_fields()");
_Static_assert(sizeof(GVDP) == 65824, "GVDP changed: re-check host_fields()");
_Static_assert(sizeof(M68kStepContext) == 288, "M68kStepContext changed: re-check host_fields()");
_Static_assert(sizeof(SegaCDAudioMix) == 131344, "SegaCDAudioMix changed: re-check host_fields()");
/* ---- host fields --------------------------------------------------------- */
/* src == NULL: zero them (capture). src = live machine: copy them (restore). */
#define HOSTF(f) do { if (src) memcpy(&dst->f, &src->f, sizeof dst->f); \
                      else memset(&dst->f, 0, sizeof dst->f); } while (0)
static void host_fields(SegaCDMachine *dst, const SegaCDMachine *src)
{
    /* devices: constant BIOS; backup RAM stays live (decision 1) */
    HOSTF(devices.bios); HOSTF(devices.backup);
    /* VDP / bus / Z80 host hooks */
    HOSTF(vdp.bus_read); HOSTF(vdp.bus_read_user); HOSTF(vdp.colour_updated); HOSTF(vdp.colour_updated_user);
    HOSTF(bus.vdp);
    HOSTF(z80.coordinator); HOSTF(z80.bus); HOSTF(z80.user); HOSTF(z80.step);
    /* machine-level host state */
    HOSTF(audio_write); HOSTF(audio_user);
    /* coordinator: bindings, callbacks, overlay tables, native code bookkeeping */
    HOSTF(coordinator.devices);
    for (unsigned n = 0; n < 2; ++n) {
        HOSTF(coordinator.cpu[n].bus); HOSTF(coordinator.cpu[n].user); HOSTF(coordinator.cpu[n].fault_escape);
        HOSTF(coordinator.cpu[n].code_span); HOSTF(coordinator.cpu[n].data_region);
        HOSTF(coordinator.cpu[n].data_read); HOSTF(coordinator.cpu[n].data_write);
        HOSTF(coordinator.cpu[n].data_active); HOSTF(coordinator.cpu[n].owned_rmw_grants);
    }
    HOSTF(coordinator.binding); HOSTF(coordinator.host_main); HOSTF(coordinator.host_user); HOSTF(coordinator.io);
    HOSTF(coordinator.host_advance); HOSTF(coordinator.host_next_event); HOSTF(coordinator.device_limit);
    HOSTF(coordinator.modules); HOSTF(coordinator.module_count); HOSTF(coordinator.native);
    HOSTF(coordinator.floor_step); HOSTF(coordinator.overlay_steps); HOSTF(coordinator.overlay_pages);
    HOSTF(coordinator.slice_ticks);
    HOSTF(coordinator.host_code_span); HOSTF(coordinator.media_cancel);
    /* counters of fast and slow code: different builds differ here */
    HOSTF(z80.native_steps); HOSTF(z80.interpreted_steps); HOSTF(z80.misses);
}
#undef HOSTF

static int at_boundary(const SegaCDMachine *m)
{
    const SegaCDCoordinator *c = &m->coordinator;
    return !c->busy[0] && !c->busy[1] && !c->external_active && !m->z80.in_step &&
           !c->cpu[0].fault_escape && !c->cpu[1].fault_escape;
}

/* ---- envelope ------------------------------------------------------------ */
enum { S_MACHINE, S_RAM, S_GLOBALS, S_FM, S_PSG, S_AUDIO, S_COUNT };
typedef struct {
    char magic[8];            /* "SCDST01" */
    uint32_t header_bytes, format;
    uint64_t layout;          /* sizes and places of the saved structs */
    uint64_t frame;           /* machine frame counter at capture */
    int64_t when;             /* time of the save, seconds since 1970 (UTC) */
    uint32_t sections, size[S_COUNT];
    uint32_t crc;             /* CRC-32 of everything after the header */
} EoteStateHeader;
typedef struct {
    uint64_t snd_frame;
    uint32_t snd_pcz, audio_cycle_counter, stamp_rebase, pending_stall;
    uint32_t view_margin, reserved;
} EoteStateGlobals;
static const char k_magic[8] = "SCDST01";

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    static uint32_t table[256]; static int ready;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = 1;
    }
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = table[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/* Two builds may exchange states when this number is the same in both. */
static uint64_t layout(void)
{
    static const uint32_t k[] = {
        sizeof(SegaCDMachine), sizeof(SegaCD), sizeof(SegaCDCoordinator), sizeof(SegaCDZ80),
        sizeof(GenesisBus), sizeof(GVDP), sizeof(M68kStepContext), sizeof(SegaCDAudioMix),
        sizeof(EoteStateHeader), sizeof(EoteStateGlobals),
        offsetof(SegaCDMachine, coordinator), offsetof(SegaCDMachine, z80), offsetof(SegaCDMachine, bus),
        offsetof(SegaCDMachine, vdp), offsetof(SegaCDMachine, line), offsetof(SegaCDMachine, pixels),
        offsetof(SegaCDMachine, result), offsetof(SegaCD, drive), offsetof(SegaCD, cdda), offsetof(SegaCD, cdc),
        offsetof(SegaCD, stamp), offsetof(SegaCD, dma), offsetof(SegaCD, prg), offsetof(SegaCD, word),
        offsetof(SegaCD, main_control), offsetof(SegaCD, sub_cycles), offsetof(SegaCDDrive, lba),
        offsetof(SegaCDDrive, cycles), offsetof(SegaCDCoordinator, cpu), offsetof(SegaCDCoordinator, interrupts),
        offsetof(SegaCDCoordinator, time), offsetof(SegaCDCoordinator, busy), offsetof(M68kStepContext, state),
        offsetof(SegaCDZ80, time), offsetof(GenesisBus, ym_addr), offsetof(GenesisBus, pad),
        offsetof(GVDP, reg), offsetof(GVDP, hint_counter)};
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < sizeof k; ++i) h = (h ^ ((const uint8_t *)k)[i]) * 1099511628211ull;
    return h;
}

/* FM/PSG cores save to a FILE: use memory streams. */
static int chip_save(int (*fn)(FILE *), uint8_t **out, size_t *n)
{
    char *buf = NULL; size_t size = 0;
    FILE *f = open_memstream(&buf, &size);
    if (!f) return 0;
    int ok = fn(f);
    if (fclose(f)) ok = 0;
    if (!ok || !size) { free(buf); return 0; }
    *out = (uint8_t *)buf; *n = size;
    return 1;
}
static int chip_load(int (*fn)(FILE *), const uint8_t *p, size_t n)
{
    FILE *f = fmemopen((void *)p, n, "rb");
    if (!f) return 0;
    int ok = fn(f) && ftell(f) == (long)n;
    fclose(f);
    return ok;
}

static SegaCDMachine s_scratch;    /* 1.6 MB; capture/restore run on one thread */
static SegaCDNativeAudio *s_audio;
static SegaCDWidescreen *s_view;
static int s_audio_known;
void eote_state_set_view(SegaCDWidescreen *view) { s_view = view; }
/* The machine's sound observer is the pipeline itself. */
static void find_audio(const SegaCDMachine *m)
{
    if (s_audio_known) return;
    s_audio = (SegaCDNativeAudio *)m->audio_user; s_audio_known = 1;
}

EoteStateResult eote_state_capture(const SegaCDMachine *m, uint8_t **blob, size_t *bytes)
{
    *blob = NULL; *bytes = 0;
    if (!m || !at_boundary(m) || (s_view && segacd_widescreen_refreshing(s_view))) return EOTE_STATE_BUSY;
    find_audio(m);
    (void)segacd_machine_pixels(m);      /* settle rows whose picture is still to be composed */
    EoteStateHeader h; memset(&h, 0, sizeof h);
    h.format = STATE_FORMAT; h.layout = layout(); h.when = (int64_t)time(NULL);
    uint8_t *fm = NULL, *psg = NULL; size_t fm_n = 0, psg_n = 0;
    if (!chip_save(ym2612_save_state, &fm, &fm_n) || !chip_save(psg_save_state, &psg, &psg_n)) {
        free(fm); free(psg); return EOTE_STATE_ERROR;
    }
    memcpy(h.magic, k_magic, 8);
    h.header_bytes = sizeof h; h.sections = S_COUNT; h.frame = m->frames;
    h.size[S_MACHINE] = sizeof(SegaCDMachine); h.size[S_RAM] = sizeof g_ram;
    h.size[S_GLOBALS] = sizeof(EoteStateGlobals); h.size[S_FM] = (uint32_t)fm_n; h.size[S_PSG] = (uint32_t)psg_n;
    h.size[S_AUDIO] = s_audio ? (uint32_t)segacd_native_audio_save(s_audio, NULL, 0) : 0;
    size_t total = sizeof h;
    for (unsigned s = 0; s < S_COUNT; ++s) total += h.size[s];
    uint8_t *b = (uint8_t *)malloc(total);
    if (!b) { free(fm); free(psg); return EOTE_STATE_NO_MEMORY; }
    uint8_t *p = b + sizeof h;
    memcpy(&s_scratch, m, sizeof s_scratch);
    host_fields(&s_scratch, NULL);
    memcpy(p, &s_scratch, sizeof s_scratch); p += sizeof s_scratch;
    memcpy(p, g_ram, sizeof g_ram); p += sizeof g_ram;
    EoteStateGlobals g; memset(&g, 0, sizeof g);
    g.snd_frame = g_snd_frame; g.snd_pcz = g_snd_pcz;
    g.audio_cycle_counter = g_audio_cycle_counter; g.stamp_rebase = g_68k_stamp_rebase;
    g.pending_stall = gvdp_rb_pending_stall();
    g.view_margin = s_view ? segacd_widescreen_spawn_margin(s_view) : 0;
    memcpy(p, &g, sizeof g); p += sizeof g;
    memcpy(p, fm, fm_n); p += fm_n;
    memcpy(p, psg, psg_n); p += psg_n;
    free(fm); free(psg);
    if (h.size[S_AUDIO] && segacd_native_audio_save(s_audio, p, h.size[S_AUDIO]) != h.size[S_AUDIO]) {
        free(b); return EOTE_STATE_ERROR;
    }
    p += h.size[S_AUDIO];
    h.crc = crc32_of(b + sizeof h, total - sizeof h);
    memcpy(b, &h, sizeof h);
    *blob = b; *bytes = total;
    return EOTE_STATE_OK;
}

/* Header + layout + CRC. Fills *h on success. */
static EoteStateResult check_blob(const uint8_t *blob, size_t bytes, EoteStateHeader *h)
{
    if (!blob || bytes < sizeof *h) return EOTE_STATE_DAMAGED;
    memcpy(h, blob, sizeof *h);
    if (memcmp(h->magic, k_magic, 8)) return EOTE_STATE_DAMAGED;
    if (h->header_bytes != sizeof *h || h->format != STATE_FORMAT || h->layout != layout() || h->sections != S_COUNT)
        return EOTE_STATE_FOREIGN;
    if (h->size[S_MACHINE] != sizeof(SegaCDMachine) || h->size[S_RAM] != sizeof g_ram ||
        h->size[S_GLOBALS] != sizeof(EoteStateGlobals) || !h->size[S_FM] || !h->size[S_PSG])
        return EOTE_STATE_DAMAGED;
    size_t total = sizeof *h;
    for (unsigned s = 0; s < S_COUNT; ++s) total += h->size[s];
    if (total != bytes) return EOTE_STATE_DAMAGED;
    if (crc32_of(blob + sizeof *h, bytes - sizeof *h) != h->crc) return EOTE_STATE_DAMAGED;
    return EOTE_STATE_OK;
}

int eote_state_info(const uint8_t *blob, size_t bytes, uint64_t *frame, int64_t *when)
{
    EoteStateHeader h;
    if (!blob || bytes < sizeof h) return 0;
    memcpy(&h, blob, sizeof h);
    if (memcmp(h.magic, k_magic, 8)) return 0;
    if (frame) *frame = h.frame;
    if (when) *when = h.when;
    return 1;
}

EoteStateResult eote_state_restore(SegaCDMachine *m, const uint8_t *blob, size_t bytes)
{
    if (!m || !at_boundary(m)) return EOTE_STATE_BUSY;
    EoteStateHeader h;
    EoteStateResult r = check_blob(blob, bytes, &h);
    if (r != EOTE_STATE_OK) return r;
    find_audio(m);
    (void)segacd_machine_pixels(m);      /* no row of the old picture may be composed later */
    const uint8_t *p = blob + sizeof h;
    /* CD audio pipeline first: its load validates before changing anything. A state
     * without one cannot continue a live pipeline (its clock would run backwards). */
    if (s_audio) {
        size_t off = sizeof h;
        for (unsigned s = 0; s < S_AUDIO; ++s) off += h.size[s];
        if (!h.size[S_AUDIO] || !segacd_native_audio_load(s_audio, blob + off, h.size[S_AUDIO]))
            return EOTE_STATE_DAMAGED;
    }
    /* machine: saved fields + live host fields + live backup RAM */
    memcpy(&s_scratch, p, sizeof s_scratch); p += sizeof s_scratch;
    host_fields(&s_scratch, m);
    memcpy(m, &s_scratch, sizeof *m);
    SegaCDCoordinator *c = &m->coordinator;
    /* Main work RAM, bus stamp globals */
    memcpy(g_ram, p, sizeof g_ram); p += sizeof g_ram;
    EoteStateGlobals g; memcpy(&g, p, sizeof g); p += sizeof g;
    g_snd_frame = (unsigned long)g.snd_frame; g_snd_pcz = g.snd_pcz;
    g_audio_cycle_counter = g.audio_cycle_counter; g_68k_stamp_rebase = g.stamp_rebase;
    gvdp_rb_set_pending_stall(g.pending_stall);
    /* all memories changed: every fast function must prove its bytes again */
    segacd_native_invalidate();
    /* FM + PSG chips (checked by the CRC; a failure here means a broken build) */
    int ok = chip_load(ym2612_load_state, p, h.size[S_FM]); p += h.size[S_FM];
    ok &= chip_load(psg_load_state, p, h.size[S_PSG]); p += h.size[S_PSG];
    /* host side: disc read-ahead (correct data, but now useless), the wide view's
     * remembered scenes, the speaker queue of the old timeline */
    if (c->media_cancel) c->media_cancel(c->io.media_user);
    if (s_view && !segacd_widescreen_restored(s_view, g.view_margin)) ok = 0;
    audio_discard_playback();
    return ok ? EOTE_STATE_OK : EOTE_STATE_ERROR;
}

void eote_state_same_time(uint8_t *to, size_t to_n, const uint8_t *from, size_t from_n)
{
    if (to_n >= sizeof(EoteStateHeader) && from_n >= sizeof(EoteStateHeader))
        memcpy(to + offsetof(EoteStateHeader, when), from + offsetof(EoteStateHeader, when), sizeof(int64_t));
}

const char *eote_state_message(EoteStateResult r)
{
    switch (r) {
    case EOTE_STATE_OK:        return "ok";
    case EOTE_STATE_BUSY:      return "not at a frame boundary";
    case EOTE_STATE_NO_MEMORY: return "out of memory";
    case EOTE_STATE_FOREIGN:   return "made by another version";
    case EOTE_STATE_DAMAGED:   return "damaged state";
    default:                  return "state error";
    }
}

/* ---- self-test ----------------------------------------------------------- */
enum { H_PICTURE, H_MAIN_RAM, H_PRG_RAM, H_WORD_RAM, H_VDP, H_MAIN_68K, H_SUB_68K, H_Z80,
       H_CD_DRIVE, H_PCM, H_GATE, H_GENBUS, H_TIMING, H_FM, H_PSG, H_AUDIO_STATE, H_AUDIO_OUT, H_COUNT };
static const char *const k_hname[H_COUNT] = {
    "picture", "main_ram", "prg_ram", "word_ram", "vdp", "main_68k", "sub_68k", "z80",
    "cd_drive", "pcm", "gate_array", "genesis_bus", "timing", "fm", "psg", "audio_pipeline", "audio_out" };
typedef struct { uint64_t h[H_COUNT]; } EoteRec;
_Static_assert((int)H_COUNT == (int)EOTE_STATE_TEST_SECTIONS, "test section count");

static uint64_t fnv(const void *data, size_t n, uint64_t h)
{
    const uint8_t *p = (const uint8_t *)data;
    while (n--) { h ^= *p++; h *= 1099511628211ull; }
    return h;
}
#define FNV0 14695981039346656037ull

/* Audio output tap: audio_flush mixes FM+PSG into the frame, then calls the
 * extra source (CD mixer: PCM + CD-DA). Hashing after it = the finished frame. */
static uint64_t s_tap_hash = FNV0, s_tap_frames;
static void audio_tap(int16_t *stereo, size_t frames, double rate)
{
    segacd_audio_mix_audio_extra_source(stereo, frames, rate);
    s_tap_hash = fnv(stereo, frames * 2 * sizeof *stereo, s_tap_hash);
    s_tap_frames += frames;
}

static uint64_t chip_hash(int (*fn)(FILE *))
{
    uint8_t *b = NULL; size_t n = 0;
    if (!chip_save(fn, &b, &n)) return 0;
    uint64_t h = fnv(b, n, FNV0);
    free(b);
    return h;
}

static void record(const SegaCDMachine *m, EoteRec *r)
{
    const SegaCD *d = &m->devices;
    const SegaCDCoordinator *c = &m->coordinator;
    const uint32_t *pixels = segacd_machine_pixels(m);
    uint64_t h = fnv(&m->width, sizeof m->width, FNV0);
    h = fnv(&m->height, sizeof m->height, h);
    for (unsigned y = 0; y < m->height && y < GVDP_MAX_HEIGHT; ++y)
        h = fnv(pixels + (size_t)y * GVDP_MAX_WIDTH, (size_t)(m->width < GVDP_MAX_WIDTH ? m->width : GVDP_MAX_WIDTH) * 4u, h);
    r->h[H_PICTURE] = h;
    r->h[H_MAIN_RAM] = fnv(g_ram, sizeof g_ram, FNV0);
    r->h[H_PRG_RAM] = fnv(d->prg, sizeof d->prg, FNV0);
    r->h[H_WORD_RAM] = fnv(d->word, sizeof d->word, FNV0);
    static GVDP v; v = m->vdp;
    v.bus_read = NULL; v.bus_read_user = NULL; v.colour_updated = NULL; v.colour_updated_user = NULL;
    r->h[H_VDP] = fnv(&v, sizeof v, FNV0);
    r->h[H_MAIN_68K] = fnv(&c->cpu[0].state, sizeof c->cpu[0].state, FNV0);
    r->h[H_SUB_68K] = fnv(&c->cpu[1].state, sizeof c->cpu[1].state, FNV0);
    h = fnv(&m->z80.state, sizeof m->z80.state, FNV0);
    h = fnv(&m->z80.time, sizeof m->z80.time, h); h = fnv(&m->z80.remainder, sizeof m->z80.remainder, h);
    h = fnv(&m->z80.retired, sizeof m->z80.retired, h); h = fnv(&m->z80.wait_ticks, sizeof m->z80.wait_ticks, h);
    h = fnv(&m->z80.irq_pending, sizeof m->z80.irq_pending, h);
    r->h[H_Z80] = fnv(m->bus.z80_ram, sizeof m->bus.z80_ram, h);
    h = fnv(&d->drive, sizeof d->drive, FNV0);
    h = fnv(&d->cdda, sizeof d->cdda, h);
    h = fnv(&d->cdc, sizeof d->cdc, h);
    h = fnv(&d->cdc_destination, sizeof d->cdc_destination, h);
    h = fnv(&d->cdc_dma_address, sizeof d->cdc_dma_address, h);
    h = fnv(&d->media_error_lba, sizeof d->media_error_lba, h);
    h = fnv(&d->media_sectors, sizeof d->media_sectors, h);
    r->h[H_CD_DRIVE] = fnv(&d->cdda_sectors, sizeof d->cdda_sectors, h);
    r->h[H_PCM] = fnv(&d->pcm, sizeof d->pcm, FNV0);
    h = fnv(&d->stamp, sizeof d->stamp, FNV0);
    h = fnv(&d->dma, sizeof d->dma, h);
    r->h[H_GATE] = fnv(&d->main_control, sizeof *d - offsetof(SegaCD, main_control), h);
    static GenesisBus b; b = m->bus; b.vdp = NULL;
    r->h[H_GENBUS] = fnv(&b, sizeof b, FNV0);
    struct { uint64_t t[2], dev, rem, waits, line, frames, bus_clock; uint32_t gen, wait_addr;
             unsigned wait_limit, main_irq, last_cpu, wait_cpu, irq4, irq6; int last, wait;
             uint8_t busy[2], sub_init, sub_run, ext, ext_stall; } t;
    memset(&t, 0, sizeof t);
    t.t[0] = c->time[0]; t.t[1] = c->time[1]; t.dev = c->device_time; t.rem = c->main_remainder;
    t.waits = c->waits; t.line = m->line; t.frames = m->frames; t.bus_clock = m->bus_clock;
    t.gen = c->reset_generation; t.wait_addr = c->wait_address; t.wait_limit = c->wait_limit;
    t.main_irq = c->main_irq; t.last_cpu = c->last_cpu; t.wait_cpu = c->wait_cpu;
    t.irq4 = m->irq4; t.irq6 = m->irq6; t.last = (int)c->last_result; t.wait = (int)c->wait_result;
    t.busy[0] = c->busy[0]; t.busy[1] = c->busy[1]; t.sub_init = c->sub_initialized;
    t.sub_run = c->sub_was_running; t.ext = c->external_active; t.ext_stall = c->external_stall_seen;
    r->h[H_TIMING] = fnv(&t, sizeof t, FNV0);
    r->h[H_FM] = chip_hash(ym2612_save_state);
    r->h[H_PSG] = chip_hash(psg_save_state);
    r->h[H_AUDIO_STATE] = 0;
    if (s_audio) {
        size_t n = segacd_native_audio_save(s_audio, NULL, 0);
        uint8_t *b = (uint8_t *)malloc(n);
        if (b && segacd_native_audio_save(s_audio, b, n) == n) r->h[H_AUDIO_STATE] = fnv(b, n, FNV0);
        free(b);
    }
    r->h[H_AUDIO_OUT] = s_tap_hash;      /* generated sound of this frame (before volume) */
    s_tap_hash = FNV0;
}

void eote_state_test_record(const SegaCDMachine *m, uint64_t h[EOTE_STATE_TEST_SECTIONS])
{
    EoteRec r; record(m, &r);
    memcpy(h, r.h, sizeof r.h);
}
const char *eote_state_test_section(unsigned i) { return i < H_COUNT ? k_hname[i] : "?"; }
void eote_state_test_tap_install(void) { audio_set_extra_source(audio_tap); s_tap_hash = FNV0; }
void eote_state_test_tap_reset(void) { s_tap_hash = FNV0; }

enum { ST_POINTS = 16 };
static struct {
    int on, failed;
    unsigned count, cur, phase;            /* phase 0 wait, 1 record A, 2 replay B */
    uint64_t at[ST_POINTS], span[ST_POINTS];
    uint8_t *blob; size_t blob_n;
    uint8_t bram[SEGACD_BACKUP_BYTES];
    EoteRec *a;
    uint64_t diff_frames, first_diff, sect_diff[H_COUNT];
    int printed;
} st;

/* A state must hold no address of this process: the next start would have
 * others. Looks for values inside the machine, the sound pipeline and the
 * program itself. Returns the number found. */
static unsigned find_pointers(const SegaCDMachine *m, const uint8_t *blob, size_t bytes)
{
    const uint64_t lo[3] = {(uintptr_t)m, (uintptr_t)s_audio, (uintptr_t)&find_pointers - 0x10000000u};
    const uint64_t n[3] = {sizeof *m, s_audio ? 0x40000u : 0, 0x20000000u};
    unsigned found = 0;
    for (size_t at = sizeof(EoteStateHeader); at + 8 <= bytes; at += 4) {
        uint64_t v; memcpy(&v, blob + at, 8);
        for (unsigned k = 0; k < 3; ++k) if (v >= lo[k] && v - lo[k] < n[k]) {
            if (++found <= 8) fprintf(stderr, "[STATE]   address of this process at byte %zu of the machine\n", at - sizeof(EoteStateHeader));
            break;
        }
    }
    return found;
}

static double ms_since(const struct timespec *t0)
{
    struct timespec t1; clock_gettime(CLOCK_MONOTONIC, &t1);
    return (double)(t1.tv_sec - t0->tv_sec) * 1e3 + (double)(t1.tv_nsec - t0->tv_nsec) / 1e6;
}

int eote_state_selftest_init(void)
{
    static int done; if (done) return st.on; done = 1;
    const char *e = getenv("EOTE_STATE_SELFTEST");
    if (!e || !*e) return 0;
    const char *p = e; uint64_t prev_end = 0, max_span = 0;
    while (*p) {
        char *end;
        unsigned long long at = strtoull(p, &end, 10);
        if (end == p || *end != ':' || st.count == ST_POINTS) goto bad;
        p = end + 1;
        unsigned long long span = strtoull(p, &end, 10);
        if (end == p || !at || !span || at <= prev_end) goto bad;
        st.at[st.count] = at; st.span[st.count] = span; ++st.count;
        prev_end = at + span; if (span > max_span) max_span = span;
        p = end;
        if (*p == ',') ++p; else if (*p) goto bad;
    }
    if (!st.count) goto bad;
    st.a = (EoteRec *)calloc((size_t)max_span, sizeof *st.a);
    if (!st.a) { fprintf(stderr, "[STATE] out of memory\n"); return -1; }
    st.on = 1;
    eote_state_test_tap_install();         /* after segacd_native_audio_create bound the mixer */
    fprintf(stderr, "[STATE] self-test: %u point(s), sound checked\n", st.count);
    return 1;
bad:
    fprintf(stderr, "[STATE] EOTE_STATE_SELFTEST must be X:span[,X:span...] with increasing frames\n");
    return -1;
}

static void report_diff(uint64_t frame, const EoteRec *a, const EoteRec *b)
{
    ++st.diff_frames;
    if (!st.first_diff) st.first_diff = frame;
    char list[512]; size_t n = 0; list[0] = 0;
    for (unsigned s = 0; s < H_COUNT; ++s) if (a->h[s] != b->h[s]) {
        ++st.sect_diff[s];
        int k = snprintf(list + n, sizeof list - n, " %s", k_hname[s]);
        if (k > 0 && (size_t)k < sizeof list - n) n += (size_t)k;
    }
    if (st.printed < 8) { fprintf(stderr, "[STATE]   frame %llu differs:%s\n", (unsigned long long)frame, list); ++st.printed; }
}

int eote_state_selftest_frame(SegaCDMachine *m)
{
    if (!st.on || st.cur >= st.count) return 0;
    uint64_t at = st.at[st.cur], span = st.span[st.cur];
    struct timespec t0;
    if (st.phase == 0) {
        /* the sound hash covers exactly one frame: start it here, since record()
         * (which also restarts it) only runs while a point is being recorded */
        s_tap_hash = FNV0;
        if (m->frames != at) return 0;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        EoteStateResult r = eote_state_capture(m, &st.blob, &st.blob_n);
        double ms = ms_since(&t0);
        if (r != EOTE_STATE_OK) { fprintf(stderr, "[STATE] capture at %llu failed: %s\n", (unsigned long long)at, eote_state_message(r)); return -1; }
        memcpy(st.bram, m->devices.backup, sizeof st.bram);
        if (find_pointers(m, st.blob, st.blob_n)) st.failed = 1;
        fprintf(stderr, "[STATE] point %u: captured frame %llu, %zu bytes, %.2f ms\n",
                st.cur + 1, (unsigned long long)at, st.blob_n, ms);
        st.phase = 1;
        return 0;
    }
    uint64_t k = m->frames - at;       /* 1..span */
    if (k < 1 || k > span) { fprintf(stderr, "[STATE] frame counter out of step (%llu)\n", (unsigned long long)m->frames); return -1; }
    EoteRec now; record(m, &now);
    if (st.phase == 1) {
        st.a[k - 1] = now;
        if (k < span) return 0;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        EoteStateResult r = eote_state_restore(m, st.blob, st.blob_n);
        double ms = ms_since(&t0);
        if (r != EOTE_STATE_OK) { fprintf(stderr, "[STATE] restore failed: %s\n", eote_state_message(r)); return -1; }
        /* test only: the user feature keeps the live backup RAM (decision 1); an exact
         * replay needs the backup RAM of frame X too (the game may save during the span) */
        memcpy(m->devices.backup, st.bram, sizeof st.bram);
        /* round trip: capturing right after the restore must give the same bytes */
        uint8_t *again = NULL; size_t again_n = 0;
        if (eote_state_capture(m, &again, &again_n) != EOTE_STATE_OK) { fprintf(stderr, "[STATE] re-capture failed\n"); return -1; }
        /* the time of the save is the one thing that may differ */
        eote_state_same_time(again, again_n, st.blob, st.blob_n);
        if (again_n != st.blob_n || memcmp(again, st.blob, again_n)) {
            size_t i = 0, n = again_n < st.blob_n ? again_n : st.blob_n;
            while (i < n && again[i] == st.blob[i]) ++i;
            fprintf(stderr, "[STATE]   round trip DIFFERS at byte %zu (header %zu, machine %zu)\n",
                    i, sizeof(EoteStateHeader), sizeof(SegaCDMachine));
            st.failed = 1;
        } else fprintf(stderr, "[STATE]   restored to frame %llu in %.2f ms, round trip identical\n",
                       (unsigned long long)m->frames, ms);
        free(again);
        st.phase = 2; st.diff_frames = 0; st.first_diff = 0; st.printed = 0;
        memset(st.sect_diff, 0, sizeof st.sect_diff);
        return 0;
    }
    if (memcmp(&st.a[k - 1], &now, sizeof now)) report_diff(m->frames, &st.a[k - 1], &now);
    if (k < span) return 0;
    if (st.diff_frames) {
        st.failed = 1;
        char list[512]; size_t n = 0; list[0] = 0;
        for (unsigned s = 0; s < H_COUNT; ++s) if (st.sect_diff[s]) {
            int w = snprintf(list + n, sizeof list - n, " %s=%llu", k_hname[s], (unsigned long long)st.sect_diff[s]);
            if (w > 0 && (size_t)w < sizeof list - n) n += (size_t)w;
        }
        fprintf(stderr, "[STATE] point %u (frame %llu, %llu frames): FAIL, %llu frames differ, first %llu;%s\n",
                st.cur + 1, (unsigned long long)at, (unsigned long long)span, (unsigned long long)st.diff_frames,
                (unsigned long long)st.first_diff, list);
    } else
        fprintf(stderr, "[STATE] point %u (frame %llu, %llu frames): PASS\n",
                st.cur + 1, (unsigned long long)at, (unsigned long long)span);
    free(st.blob); st.blob = NULL; st.blob_n = 0;
    st.phase = 0; ++st.cur;
    if (st.cur < st.count) return 0;
    fprintf(stderr, "[STATE] self-test %s (sound frames checked: %llu samples)\n",
            st.failed ? "FAILED" : "PASSED", (unsigned long long)s_tap_frames);
    free(st.a); st.a = NULL; st.on = 0;
    return st.failed ? -1 : 1;
}

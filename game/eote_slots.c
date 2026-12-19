/* Save state slot files, from VayRecomp's vay_slots.c; the dates and the undo
 * slot follow the Albert Odyssey port. See eote_slots.h. */
#include "eote_slots.h"
#include "eote_state.h"
#include "backup.h"              /* segacd_atomic_file_store: temp file, flush, rename */
#include <SDL2/SDL.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

enum { MAX_STATE_BYTES = 64 * 1024 * 1024 };
static char s_dir[4096];
static int s_ready;

/* One background write at a time. The worker owns only its captured blob. */
static struct {
    SDL_Thread *thread;
    SDL_atomic_t done;
    int ok, slot; int64_t when;
    uint8_t *blob; size_t bytes;
    char path[4200];
} w;
static char s_note[160]; static int s_note_code;   /* finished write not yet reported */

static int slot_path(int slot, char *out, size_t n)
{
    if (!s_ready || slot < 1 || slot > EOTE_SLOTS) return 0;
    int k = slot == EOTE_SLOT_UNDO ? snprintf(out, n, "%s/sonic_state_undo.bin", s_dir)
                                   : snprintf(out, n, "%s/sonic_state_%d.bin", s_dir, slot);
    return k > 0 && (size_t)k < n;
}

int eote_slots_init(const char *backup_path)
{
    s_ready = 0;
    if (!backup_path) return 0;
    const char *slash = strrchr(backup_path, '/');
    int k = slash ? snprintf(s_dir, sizeof s_dir, "%.*s/states", (int)(slash - backup_path), backup_path)
                  : snprintf(s_dir, sizeof s_dir, "states");
    if (k <= 0 || (size_t)k >= sizeof s_dir - 32) return 0;
    s_ready = 1;
    return 1;
}
const char *eote_slots_dir(void) { return s_ready ? s_dir : ""; }

int eote_slots_when(int slot, int64_t *when)
{
    char p[4200]; uint8_t head[256];
    if (w.thread && w.slot == slot) { if (when) *when = w.when; return 1; }   /* being written now */
    if (!slot_path(slot, p, sizeof p)) return 0;
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    return eote_state_info(head, n, NULL, when);
}
int eote_slots_exists(int slot) { return eote_slots_when(slot, NULL); }

void eote_slots_message(EoteSlotResult r, int slot, int saving, char *out, size_t n)
{
    char name[16];
    if (slot == EOTE_SLOT_UNDO) snprintf(name, sizeof name, "undo"); else snprintf(name, sizeof name, "%d", slot);
    switch (r) {
    case EOTE_SLOT_OK:
        if (slot == EOTE_SLOT_UNDO && !saving) snprintf(out, n, "Load undone");
        else snprintf(out, n, saving ? "State %s saved" : "State %s loaded", name);
        break;
    case EOTE_SLOT_SAVING:  snprintf(out, n, "Saving state %s...", name); break;
    case EOTE_SLOT_EMPTY:   snprintf(out, n, "State %s is empty", name); break;
    case EOTE_SLOT_FOREIGN: snprintf(out, n, "State %s was made by another version", name); break;
    case EOTE_SLOT_DAMAGED: snprintf(out, n, "State %s is damaged", name); break;
    case EOTE_SLOT_BUSY:    snprintf(out, n, "Not now, try again"); break;
    default:                snprintf(out, n, saving ? "Could not save state %s" : "Could not load state %s", name); break;
    }
}

static int writer(void *unused)
{
    (void)unused;
    w.ok = segacd_atomic_file_store(w.path, w.blob, w.bytes) != 0;
    SDL_AtomicSet(&w.done, 1);
    return 0;
}

/* Join the finished (or still running, wait = 1) write and keep its message. */
static void collect(int wait)
{
    if (!w.thread) return;
    if (!wait && !SDL_AtomicGet(&w.done)) return;
    SDL_WaitThread(w.thread, NULL);
    w.thread = NULL;
    free(w.blob); w.blob = NULL;
    eote_slots_message(w.ok ? EOTE_SLOT_OK : EOTE_SLOT_FAILED, w.slot, 1, s_note, sizeof s_note);
    s_note_code = w.ok ? (w.slot == EOTE_SLOT_UNDO ? 0 : 1) : -1;
    if (!w.ok) fprintf(stderr, "[SLOTS] write failed: %s\n", w.path);
}

int eote_slots_poll(char *out, size_t n)
{
    collect(0);
    if (!s_note_code) return 0;
    snprintf(out, n, "%s", s_note);
    int code = s_note_code; s_note_code = 0;
    return code;
}

void eote_slots_shutdown(void) { collect(1); }

static int make_dir(void)
{
    if (mkdir(s_dir, 0755) == 0 || errno == EEXIST) return 1;
    fprintf(stderr, "[SLOTS] cannot create %s: %s\n", s_dir, strerror(errno));
    return 0;
}
/* Takes the blob. One write at a time: the caller has collected the last. */
static EoteSlotResult write_slot(int slot, uint8_t *blob, size_t bytes)
{
    if (!slot_path(slot, w.path, sizeof w.path) || !make_dir()) { free(blob); return EOTE_SLOT_FAILED; }
    w.blob = blob; w.bytes = bytes; w.slot = slot; w.ok = 0; w.when = 0;
    (void)eote_state_info(blob, bytes, NULL, &w.when);
    SDL_AtomicSet(&w.done, 0);
    w.thread = SDL_CreateThread(writer, "eote-state-write", NULL);
    if (!w.thread) { writer(NULL); free(w.blob); w.blob = NULL;      /* no thread: write now */
        return w.ok ? EOTE_SLOT_OK : EOTE_SLOT_FAILED; }
    return EOTE_SLOT_SAVING;
}
static EoteSlotResult slot_result(EoteStateResult r)
{
    switch (r) {
    case EOTE_STATE_OK:      return EOTE_SLOT_OK;
    case EOTE_STATE_FOREIGN: return EOTE_SLOT_FOREIGN;
    case EOTE_STATE_DAMAGED: return EOTE_SLOT_DAMAGED;
    case EOTE_STATE_BUSY:    return EOTE_SLOT_BUSY;
    default:                 return EOTE_SLOT_FAILED;
    }
}

EoteSlotResult eote_slots_save(const SegaCDMachine *m, int slot)
{
    if (slot < 1 || slot >= EOTE_SLOT_UNDO || !s_ready) return EOTE_SLOT_FAILED;
    collect(1);                                    /* one write at a time */
    uint8_t *blob = NULL; size_t bytes = 0;
    EoteStateResult r = eote_state_capture(m, &blob, &bytes);
    return r == EOTE_STATE_OK ? write_slot(slot, blob, bytes) : slot_result(r);
}

/* Whole file into memory. EMPTY when missing. */
static EoteSlotResult read_slot(int slot, uint8_t **out, size_t *bytes)
{
    char path[4200];
    *out = NULL; *bytes = 0;
    if (!slot_path(slot, path, sizeof path)) return EOTE_SLOT_FAILED;
    FILE *f = fopen(path, "rb");
    if (!f) return errno == ENOENT ? EOTE_SLOT_EMPTY : EOTE_SLOT_FAILED;
    EoteSlotResult res = EOTE_SLOT_FAILED;
    long size = -1;
    if (!fseek(f, 0, SEEK_END)) size = ftell(f);
    if (size == 0) res = EOTE_SLOT_EMPTY;
    else if (size < 0 || size > MAX_STATE_BYTES || fseek(f, 0, SEEK_SET)) res = size > 0 ? EOTE_SLOT_DAMAGED : EOTE_SLOT_FAILED;
    else {
        uint8_t *b = (uint8_t *)malloc((size_t)size);
        if (b && fread(b, 1, (size_t)size, f) == (size_t)size) { *out = b; *bytes = (size_t)size; res = EOTE_SLOT_OK; }
        else free(b);
    }
    fclose(f);
    return res;
}

/* The game as it is goes to the undo slot, but only once the load has worked:
 * a damaged or foreign state changes nothing. Loading "undo" swaps the two. */
EoteSlotResult eote_slots_load(SegaCDMachine *m, int slot)
{
    collect(1);                                    /* never read while a slot is being written */
    uint8_t *blob = NULL, *before = NULL; size_t bytes = 0, before_n = 0;
    EoteSlotResult res = read_slot(slot, &blob, &bytes);
    if (res != EOTE_SLOT_OK) return res;
    res = slot_result(eote_state_capture(m, &before, &before_n));
    if (res == EOTE_SLOT_OK) res = slot_result(eote_state_restore(m, blob, bytes));
    free(blob);
    if (res != EOTE_SLOT_OK) { free(before); return res; }
    if (write_slot(EOTE_SLOT_UNDO, before, before_n) == EOTE_SLOT_FAILED)
        fprintf(stderr, "[SLOTS] the undo state could not be written\n");
    return EOTE_SLOT_OK;
}

/* ---- restart test ---------------------------------------------------------- */
typedef struct { char magic[8]; uint64_t at, span; uint32_t sections, reserved; } RecHeader;
static const char k_rec_magic[8] = "SCDRT01";
typedef uint64_t RecRow[EOTE_STATE_TEST_SECTIONS];
static struct {
    int mode, slot, phase, failed, printed;        /* mode 1 save, 2 load; phase 0 before, 1 running */
    uint64_t at, span, diff_frames, first_diff, sect_diff[EOTE_STATE_TEST_SECTIONS];
    char rec[4096];
    RecRow *rows;
} t;

int eote_slots_test_init(void)
{
    static int done; if (done) return t.mode != 0; done = 1;
    const char *e = getenv("EOTE_STATE_RESTART_TEST");
    if (!e || !*e) return 0;
    unsigned long long at = 0, span = 0; int slot = 0, used = 0;
    if (sscanf(e, "save:%llu:%llu:%d:%n", &at, &span, &slot, &used) == 3 && used && e[used]) {
        t.mode = 1; t.at = at; t.span = span;
    } else if (sscanf(e, "load:%d:%n", &slot, &used) == 1 && used && e[used]) {
        t.mode = 2;
    } else goto bad;
    if (slot < 1 || slot >= EOTE_SLOT_UNDO || (t.mode == 1 && (!at || !span))) goto bad;
    snprintf(t.rec, sizeof t.rec, "%s", e + used);
    t.slot = slot;
    if (!s_ready) { fprintf(stderr, "[SLOTS] no states folder\n"); return -1; }
    if (t.mode == 1) {
        t.rows = (RecRow *)calloc((size_t)t.span, sizeof *t.rows);
        if (!t.rows) return -1;
    }
    eote_state_test_tap_install();
    fprintf(stderr, "[SLOTS] restart test: %s slot %d (%s)\n", t.mode == 1 ? "save" : "load", slot, s_dir);
    return 1;
bad:
    fprintf(stderr, "[SLOTS] EOTE_STATE_RESTART_TEST must be save:X:span:slot:file or load:slot:file\n");
    return -1;
}

static int test_save_frame(SegaCDMachine *m)
{
    if (!t.phase) {
        if (m->frames != t.at) { eote_state_test_tap_reset(); return 0; }
        EoteSlotResult r = eote_slots_save(m, t.slot);
        if (r != EOTE_SLOT_SAVING && r != EOTE_SLOT_OK) {
            char msg[160]; eote_slots_message(r, t.slot, 1, msg, sizeof msg);
            fprintf(stderr, "[SLOTS] save at frame %llu: %s\n", (unsigned long long)t.at, msg); return -1;
        }
        eote_state_test_tap_reset();
        t.phase = 1;
        return 0;
    }
    uint64_t k = m->frames - t.at;
    if (k < 1 || k > t.span) return -1;
    eote_state_test_record(m, t.rows[k - 1]);
    if (k < t.span) return 0;
    eote_slots_shutdown();
    char msg[160];
    if (eote_slots_poll(msg, sizeof msg)) fprintf(stderr, "[SLOTS] %s\n", msg);
    if (!eote_slots_exists(t.slot)) { fprintf(stderr, "[SLOTS] slot file missing after the save\n"); return -1; }
    FILE *f = fopen(t.rec, "wb");
    RecHeader h; memset(&h, 0, sizeof h);
    memcpy(h.magic, k_rec_magic, 8); h.at = t.at; h.span = t.span; h.sections = EOTE_STATE_TEST_SECTIONS;
    int ok = f && fwrite(&h, sizeof h, 1, f) == 1 && fwrite(t.rows, sizeof *t.rows, (size_t)t.span, f) == (size_t)t.span;
    if (f && fclose(f)) ok = 0;
    if (!ok) { fprintf(stderr, "[SLOTS] cannot write %s\n", t.rec); return -1; }
    fprintf(stderr, "[SLOTS] saved slot %d at frame %llu, recorded %llu frames\n",
            t.slot, (unsigned long long)t.at, (unsigned long long)t.span);
    return 1;
}

static int test_load_start(SegaCDMachine *m)
{
    FILE *f = fopen(t.rec, "rb");
    RecHeader h;
    if (!f || fread(&h, sizeof h, 1, f) != 1 || memcmp(h.magic, k_rec_magic, 8) ||
        h.sections != EOTE_STATE_TEST_SECTIONS || !h.span || h.span > 1000000) {
        if (f) fclose(f);
        fprintf(stderr, "[SLOTS] cannot read %s (run the save half first)\n", t.rec); return -1;
    }
    t.at = h.at; t.span = h.span;
    t.rows = (RecRow *)calloc((size_t)t.span, sizeof *t.rows);
    int ok = t.rows && fread(t.rows, sizeof *t.rows, (size_t)t.span, f) == (size_t)t.span;
    fclose(f);
    if (!ok) { fprintf(stderr, "[SLOTS] %s is short\n", t.rec); return -1; }
    uint64_t before = m->frames;
    EoteSlotResult r = eote_slots_load(m, t.slot);
    char msg[160]; eote_slots_message(r, t.slot, 0, msg, sizeof msg);
    fprintf(stderr, "[SLOTS] frame %llu: %s\n", (unsigned long long)before, msg);
    if (r != EOTE_SLOT_OK) return -1;
    if (m->frames != t.at) { fprintf(stderr, "[SLOTS] loaded frame %llu, expected %llu\n",
                                     (unsigned long long)m->frames, (unsigned long long)t.at); return -1; }
    /* after a restart every host pointer differs: a capture right after the load
     * must still give exactly the bytes of the file */
    uint8_t *file = NULL, *again = NULL; size_t file_n = 0, again_n = 0;
    if (read_slot(t.slot, &file, &file_n) != EOTE_SLOT_OK || eote_state_capture(m, &again, &again_n) != EOTE_STATE_OK) {
        free(file); free(again); fprintf(stderr, "[SLOTS] re-capture failed\n"); return -1;
    }
    eote_state_same_time(again, again_n, file, file_n);      /* the time of the save may differ */
    if (file_n != again_n || memcmp(file, again, file_n)) {
        size_t i = 0, n = file_n < again_n ? file_n : again_n;
        while (i < n && file[i] == again[i]) ++i;
        fprintf(stderr, "[SLOTS]   capture after the load DIFFERS from the file at byte %zu\n", i);
        t.failed = 1;
    } else fprintf(stderr, "[SLOTS]   capture after the load identical to the file (%zu bytes)\n", file_n);
    free(file); free(again);
    eote_state_test_tap_reset();
    t.phase = 1;
    return 0;
}

static int test_load_frame(SegaCDMachine *m)
{
    if (!t.phase) return test_load_start(m);
    uint64_t k = m->frames - t.at;
    if (k < 1 || k > t.span) return -1;
    RecRow now; eote_state_test_record(m, now);
    if (memcmp(now, t.rows[k - 1], sizeof now)) {
        ++t.diff_frames; if (!t.first_diff) t.first_diff = m->frames;
        char list[512]; size_t n = 0; list[0] = 0;
        for (unsigned s = 0; s < EOTE_STATE_TEST_SECTIONS; ++s) if (now[s] != t.rows[k - 1][s]) {
            ++t.sect_diff[s];
            int q = snprintf(list + n, sizeof list - n, " %s", eote_state_test_section(s));
            if (q > 0 && (size_t)q < sizeof list - n) n += (size_t)q;
        }
        if (t.printed < 8) { fprintf(stderr, "[SLOTS]   frame %llu differs:%s\n", (unsigned long long)m->frames, list); ++t.printed; }
    }
    if (k < t.span) return 0;
    if (t.diff_frames) {
        t.failed = 1;
        char list[512]; size_t n = 0; list[0] = 0;
        for (unsigned s = 0; s < EOTE_STATE_TEST_SECTIONS; ++s) if (t.sect_diff[s]) {
            int q = snprintf(list + n, sizeof list - n, " %s=%llu", eote_state_test_section(s), (unsigned long long)t.sect_diff[s]);
            if (q > 0 && (size_t)q < sizeof list - n) n += (size_t)q;
        }
        fprintf(stderr, "[SLOTS] restart replay (frame %llu, %llu frames): FAIL, %llu frames differ, first %llu;%s\n",
                (unsigned long long)t.at, (unsigned long long)t.span, (unsigned long long)t.diff_frames,
                (unsigned long long)t.first_diff, list);
    } else
        fprintf(stderr, "[SLOTS] restart replay (frame %llu, %llu frames): %s\n",
                (unsigned long long)t.at, (unsigned long long)t.span, t.failed ? "frames PASS, capture FAIL" : "PASS");
    return t.failed ? -1 : 1;
}

int eote_slots_test_frame(SegaCDMachine *m)
{
    if (t.mode == 1) return test_save_frame(m);
    if (t.mode == 2) return test_load_frame(m);
    return 0;
}

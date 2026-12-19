/* Save states: the whole machine at a frame boundary (eote_state.c).
 * Not in a state: backup RAM (loading never rolls back the saves made in the
 * game), the BIOS, host pointers. Call only between completed frames, after
 * the frame's sound was finished. */
#ifndef EOTE_STATE_H
#define EOTE_STATE_H
#include <stddef.h>
#include <stdint.h>
#include "machine.h"
#include "audio_native.h"
#include "sonic_cd_widescreen.h"

typedef enum {
    EOTE_STATE_OK = 0,
    EOTE_STATE_BUSY,        /* not possible at this moment */
    EOTE_STATE_NO_MEMORY,
    EOTE_STATE_FOREIGN,     /* made by a version with another layout */
    EOTE_STATE_DAMAGED,     /* wrong size / checksum */
    EOTE_STATE_ERROR
} EoteStateResult;

/* The wide view (NULL = none); its remembered scenes are dropped by a load. */
void eote_state_set_view(SegaCDWidescreen *view);
/* *blob = malloc'd state (free() it), *bytes = its size. */
EoteStateResult eote_state_capture(const SegaCDMachine *m, uint8_t **blob, size_t *bytes);
/* Checks header, layout and CRC first: on these errors nothing changes.
 * Keeps the live backup RAM. */
EoteStateResult eote_state_restore(SegaCDMachine *m, const uint8_t *blob, size_t bytes);
/* Frame and time of the save; 0 when this is not a state. */
int eote_state_info(const uint8_t *blob, size_t bytes, uint64_t *frame, int64_t *when);
/* Test helper: gives `to` the save time of `from`. */
void eote_state_same_time(uint8_t *to, size_t to_n, const uint8_t *from, size_t from_n);
const char *eote_state_message(EoteStateResult r);

/* Test helpers: per-frame section hashes and a tap on the finished sound. */
enum { EOTE_STATE_TEST_SECTIONS = 17 };
void eote_state_test_record(const SegaCDMachine *m, uint64_t h[EOTE_STATE_TEST_SECTIONS]);
const char *eote_state_test_section(unsigned i);
void eote_state_test_tap_install(void);
void eote_state_test_tap_reset(void);

/* Self-test: EOTE_STATE_SELFTEST="X:span[,X2:span2...]". At frame X: capture;
 * record span frames; restore; play them again with the same replayed buttons;
 * compare every frame, section by section; print PASS or the differences.
 * init: 0 off, 1 on, -1 bad setting. frame: call at the safe point of every
 * frame; 0 = running, 1 = all points passed, -1 = a failure. */
int eote_state_selftest_init(void);
int eote_state_selftest_frame(SegaCDMachine *m);
#endif

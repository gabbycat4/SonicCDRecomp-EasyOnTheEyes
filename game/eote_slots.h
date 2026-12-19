/* Save state slots 1 to 9 and "undo": files states/sonic_state_N.bin in the
 * folder of the backup RAM file. Save = capture at the safe point, then a
 * worker thread writes a temporary file and replaces the slot; "saved" is
 * reported only after that. Main thread only; save and load at the safe point. */
#ifndef EOTE_SLOTS_H
#define EOTE_SLOTS_H
#include <stddef.h>
#include <stdint.h>
#include "machine.h"

enum { EOTE_SLOT_UNDO = 10, EOTE_SLOTS = 10 };
typedef enum {
    EOTE_SLOT_OK = 0,
    EOTE_SLOT_SAVING,      /* captured; the write finishes later (eote_slots_poll) */
    EOTE_SLOT_EMPTY,
    EOTE_SLOT_FOREIGN,     /* made by a version with another layout */
    EOTE_SLOT_DAMAGED,
    EOTE_SLOT_BUSY,
    EOTE_SLOT_FAILED
} EoteSlotResult;

int  eote_slots_init(const char *backup_path);
const char *eote_slots_dir(void);
int  eote_slots_exists(int slot);
/* 1 and the time of the save (seconds since 1970) when the slot has a state. */
int  eote_slots_when(int slot, int64_t *when);
EoteSlotResult eote_slots_save(const SegaCDMachine *m, int slot);
EoteSlotResult eote_slots_load(SegaCDMachine *m, int slot);
void eote_slots_message(EoteSlotResult r, int slot, int saving, char *out, size_t n);
/* Each frame: a finished write gives its message and 1 (ok) or -1 (failed). */
int  eote_slots_poll(char *out, size_t n);
void eote_slots_shutdown(void);

/* Restart test, two launches with the same buttons:
 *   EOTE_STATE_RESTART_TEST=save:X:span:slot:recfile   then   load:slot:recfile
 * init: 0 off, 1 on. frame: 0 running, 1 done / PASS, -1 FAIL. */
int  eote_slots_test_init(void);
int  eote_slots_test_frame(SegaCDMachine *m);
#endif

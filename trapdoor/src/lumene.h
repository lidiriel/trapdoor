/*
 * Lumene screen IR protocol (measured in step 1).
 *
 *   38 kHz carrier, no header, 32 bits MSB first, pulse-width coding:
 *     1 = mark 1290 us + space 420 us
 *     0 = mark 430 us + space 1230 us
 *   The last bit has no trailing space. The remote sends each frame 3 times.
 */
#ifndef LUMENE_H_
#define LUMENE_H_

#include <stdint.h>
#include "ir_rx.h"

#define LUMENE_UP   0xF011DDDEU
#define LUMENE_DOWN 0xF041EE1FU
#define LUMENE_STOP 0xF021CCDDU

/* Gap between the repeated frames (to be checked against the real remote) */
#define LUMENE_REPEAT_GAP_MS 30
#define LUMENE_REPEATS       3

/* Decode a received frame. Returns 0 and the 32-bit code, or -EINVAL. */
int lumene_decode(const struct ir_frame *f, uint32_t *code);

/* Send a code LUMENE_REPEATS times on IRemeMain. */
int lumene_send(uint32_t code);

const char *lumene_name(uint32_t code);

#endif /* LUMENE_H_ */

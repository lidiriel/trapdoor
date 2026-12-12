/*
 * IR transmitter: 38 kHz carrier on a PWM output.
 */
#ifndef IR_TX_H_
#define IR_TX_H_

#include <stdint.h>

/* Initialise the transmitter on the zephyr,user "ir_main_tx" PWM. */
int ir_tx_init(void);

/* Send mark/space durations in microseconds, starting with a mark.
 * Blocks for the duration of the frame.
 */
int ir_tx_send_raw(const uint16_t *us, uint16_t count);

#endif /* IR_TX_H_ */

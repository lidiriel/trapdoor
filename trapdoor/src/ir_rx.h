/*
 * IR receiver: captures one IR frame as a list of mark/space durations.
 */
#ifndef IR_RX_H_
#define IR_RX_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>

#define IR_FRAME_MAX_EDGES 200

/* A captured frame: durations in microseconds, starting with a mark
 * (carrier on). Even indexes are marks, odd indexes are spaces.
 */
struct ir_frame {
	uint32_t start_us; /* TIMER2 time of the first edge (wraps every ~71 min) */
	uint16_t count;
	uint16_t us[IR_FRAME_MAX_EDGES];
	bool overflow;
};

/* Initialise the receiver on the zephyr,user ir-main-rx-gpios pin. */
int ir_rx_init(void);

/* Diagnostics: number of edges seen on the pin since boot, and its current
 * logical level (1 = mark / carrier present, 0 = idle).
 */
uint32_t ir_rx_edge_count(void);
int ir_rx_level(void);

/* Block until a complete frame is received (or timeout). Returns 0 on success. */
int ir_rx_get_frame(struct ir_frame *frame, k_timeout_t timeout);

#endif /* IR_RX_H_ */

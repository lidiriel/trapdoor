/*
 * Trapdoor angle from the XIAO Sense accelerometer (LSM6DS3TR-C).
 *
 * The board is fixed on the trapdoor. Gravity, seen from the board, rotates
 * around the hinge axis when the trapdoor moves. Two calibration points give
 * the hinge axis and the zero:
 *   - "zero": gravity with the trapdoor closed (0 deg, horizontal)
 *   - "open": gravity with the trapdoor fully open (~50 deg)
 * The angle is then measured around the hinge axis, so the board can be
 * mounted in any orientation.
 */
#ifndef ANGLE_H_
#define ANGLE_H_

#include <stdbool.h>
#include <stdint.h>

enum angle_cal_state {
	ANGLE_CAL_NONE,      /* no calibration: tilt of the board's Z axis */
	ANGLE_CAL_ZERO,      /* zero only: unsigned angle from the closed position */
	ANGLE_CAL_FULL,      /* zero + open: signed angle around the hinge axis */
};

struct angle_reading {
	float deg;           /* filtered angle in degrees */
	float g[3];          /* filtered gravity vector, m/s^2 (board axes) */
	float g_norm;        /* |g| in m/s^2 (should be ~9.81 at rest) */
	bool steady;         /* true if |g| is within 5 % of 1 g (no strong shaking) */
	enum angle_cal_state cal;
	float open_deg;      /* angle of the calibrated open position (ANGLE_CAL_FULL) */
};

/* Start the IMU sampling thread (50 Hz) and load the calibration from flash. */
int angle_init(void);

/* Latest filtered reading. Returns -EAGAIN until the first samples arrive. */
int angle_get(struct angle_reading *r);

/* Calibration: average the gravity vector over ~1 s at the current position
 * and save it to flash. Blocks for about 1 s.
 */
int angle_cal_zero(void);
int angle_cal_open(void);
int angle_cal_clear(void);

/* Open target: angle (deg) at which the opening movement stops.
 * Default 60 deg, saved in flash. Must stay below the motor's end-stop (62 deg).
 */
#define ANGLE_OPEN_TARGET_DEFAULT 60.0f
float angle_get_open_target(void);
int angle_set_open_target(float deg);

/* Low-pass filter time constant in milliseconds (default 200 ms). */
void angle_set_filter_ms(uint32_t tau_ms);
uint32_t angle_get_filter_ms(void);

#endif /* ANGLE_H_ */

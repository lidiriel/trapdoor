/*
 * IR transmitter.
 *
 * The 38 kHz carrier comes from PWM1 (33 % duty cycle). A mark switches the
 * carrier on, a space switches it off; durations are timed with k_busy_wait().
 * The nRF PWM applies a new duty cycle at the end of the current carrier
 * period (26 us), well within the +/-25 % tolerance of IR receivers.
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/pwm.h>

#include "ir_tx.h"

static const struct pwm_dt_spec ir_pwm =
	PWM_DT_SPEC_GET_BY_NAME(DT_PATH(zephyr_user), ir_main_tx);

static K_MUTEX_DEFINE(tx_lock);

static inline int carrier(bool on)
{
	return pwm_set_pulse_dt(&ir_pwm, on ? ir_pwm.period / 3U : 0U);
}

int ir_tx_init(void)
{
	if (!pwm_is_ready_dt(&ir_pwm)) {
		return -ENODEV;
	}
	return carrier(false);
}

int ir_tx_send_raw(const uint16_t *us, uint16_t count)
{
	int err = 0;

	k_mutex_lock(&tx_lock, K_FOREVER);
	for (uint16_t i = 0; i < count && !err; i++) {
		err = carrier((i % 2U) == 0U);
		k_busy_wait(us[i]);
	}
	if (!err) {
		err = carrier(false);
	}
	k_mutex_unlock(&tx_lock);

	return err;
}

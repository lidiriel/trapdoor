/*
 * Lumene screen IR protocol: encoder and decoder.
 */
#include <errno.h>
#include <zephyr/kernel.h>

#include "lumene.h"
#include "ir_tx.h"

#define BITS       32
#define MARK_ONE   1290
#define SPACE_ONE  420
#define MARK_ZERO  430
#define SPACE_ZERO 1230
/* A mark longer than this is a 1 (halfway between 430 and 1290) */
#define MARK_SPLIT 860

int lumene_decode(const struct ir_frame *f, uint32_t *code)
{
	uint32_t v = 0;

	/* 32 marks + 31 spaces */
	if (f->count != 2 * BITS - 1) {
		return -EINVAL;
	}

	for (int bit = 0; bit < BITS; bit++) {
		uint16_t mark = f->us[2 * bit];

		if (mark < 300 || mark > 1600) {
			return -EINVAL;
		}
		v = (v << 1) | (mark > MARK_SPLIT ? 1U : 0U);

		/* Each bit lasts about 1700 us: mark + space */
		if (bit < BITS - 1) {
			uint32_t period = mark + f->us[2 * bit + 1];

			if (period < 1400 || period > 2000) {
				return -EINVAL;
			}
		}
	}

	*code = v;
	return 0;
}

int lumene_send(uint32_t code)
{
	uint16_t us[2 * BITS - 1];
	int err = 0;

	for (int bit = 0; bit < BITS; bit++) {
		bool one = (code >> (BITS - 1 - bit)) & 1U;

		us[2 * bit] = one ? MARK_ONE : MARK_ZERO;
		if (bit < BITS - 1) {
			us[2 * bit + 1] = one ? SPACE_ONE : SPACE_ZERO;
		}
	}

	for (int r = 0; r < LUMENE_REPEATS && !err; r++) {
		if (r > 0) {
			k_msleep(LUMENE_REPEAT_GAP_MS);
		}
		err = ir_tx_send_raw(us, ARRAY_SIZE(us));
	}
	return err;
}

const char *lumene_name(uint32_t code)
{
	switch (code) {
	case LUMENE_UP:
		return "UP";
	case LUMENE_DOWN:
		return "DOWN";
	case LUMENE_STOP:
		return "STOP";
	default:
		return "?";
	}
}

/*
 * NEC protocol decoder.
 *
 *   Frame : 9 ms mark, 4.5 ms space, 32 bits, 562 us stop mark
 *   Bit   : 562 us mark + 562 us space (0) or 1687 us space (1), LSB first
 *   Data  : address, ~address (or 16-bit address), command, ~command
 *   Repeat: 9 ms mark, 2.25 ms space, 562 us mark
 */
#include <stdbool.h>
#include "ir_decode.h"

/* Accept +/- 25 % on each duration (receiver output distortion) */
static bool near(uint16_t measured, uint16_t expected)
{
	uint32_t tol = expected / 4U;

	return (measured >= expected - tol) && (measured <= expected + tol);
}

enum ir_proto ir_decode(const struct ir_frame *f, struct ir_code *code)
{
	code->proto = IR_PROTO_UNKNOWN;
	code->address = 0;
	code->command = 0;
	code->raw = 0;

	if (f->count < 3 || !near(f->us[0], 9000)) {
		return IR_PROTO_UNKNOWN;
	}

	/* Repeat code: 9 ms mark, 2.25 ms space, stop mark */
	if (near(f->us[1], 2250) && f->count == 3) {
		code->proto = IR_PROTO_NEC_REPEAT;
		return code->proto;
	}

	/* Full frame: header (2) + 32 bits * 2 + stop mark = 67 durations */
	if (!near(f->us[1], 4500) || f->count < 67) {
		return IR_PROTO_UNKNOWN;
	}

	uint32_t raw = 0;

	for (int bit = 0; bit < 32; bit++) {
		uint16_t mark = f->us[2 + 2 * bit];
		uint16_t space = f->us[3 + 2 * bit];

		if (!near(mark, 562)) {
			return IR_PROTO_UNKNOWN;
		}
		if (near(space, 1687)) {
			raw |= (1UL << bit);
		} else if (!near(space, 562)) {
			return IR_PROTO_UNKNOWN;
		}
	}

	uint8_t addr_lo = raw & 0xFF;
	uint8_t addr_hi = (raw >> 8) & 0xFF;
	uint8_t cmd = (raw >> 16) & 0xFF;
	uint8_t cmd_inv = (raw >> 24) & 0xFF;

	if ((uint8_t)~cmd != cmd_inv) {
		return IR_PROTO_UNKNOWN; /* corrupted frame */
	}

	code->raw = raw;
	code->command = cmd;
	if ((uint8_t)~addr_lo == addr_hi) {
		code->proto = IR_PROTO_NEC;
		code->address = addr_lo;
	} else {
		code->proto = IR_PROTO_NEC_EXT;
		code->address = ((uint16_t)addr_hi << 8) | addr_lo;
	}
	return code->proto;
}

const char *ir_proto_name(enum ir_proto proto)
{
	switch (proto) {
	case IR_PROTO_NEC:
		return "NEC";
	case IR_PROTO_NEC_EXT:
		return "NEC-ext";
	case IR_PROTO_NEC_REPEAT:
		return "NEC-repeat";
	default:
		return "unknown";
	}
}

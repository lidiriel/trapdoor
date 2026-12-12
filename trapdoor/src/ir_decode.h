/*
 * IR protocol decoding.
 */
#ifndef IR_DECODE_H_
#define IR_DECODE_H_

#include <stdint.h>
#include "ir_rx.h"

enum ir_proto {
	IR_PROTO_UNKNOWN,
	IR_PROTO_NEC,        /* 8-bit address + inverted address */
	IR_PROTO_NEC_EXT,    /* 16-bit address (used by Epson) */
	IR_PROTO_NEC_REPEAT, /* "button held" repeat code */
};

struct ir_code {
	enum ir_proto proto;
	uint16_t address;
	uint8_t command;
	uint32_t raw; /* 32 data bits, LSB first as sent */
};

/* Decode a frame. Returns the protocol found (IR_PROTO_UNKNOWN if none). */
enum ir_proto ir_decode(const struct ir_frame *frame, struct ir_code *code);

const char *ir_proto_name(enum ir_proto proto);

#endif /* IR_DECODE_H_ */

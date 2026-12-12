/*
 * IR receiver for a 38 kHz demodulating module (VS1838B).
 *
 * Each edge of the receiver output is timestamped in the GPIO interrupt with
 * TIMER2 (1 MHz). A frame ends when no edge is seen for IR_FRAME_GAP_MS; the
 * finished frame is then handed to the application through a message queue.
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/counter.h>

#include "ir_rx.h"

/* Silence after the last edge that ends a frame (NEC frame gap is ~40 ms,
 * repeat codes come every ~108 ms; 15 ms separates frames safely).
 */
#define IR_FRAME_GAP_MS 15

static const struct gpio_dt_spec ir_pin =
	GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), ir_main_rx_gpios);
static const struct device *const ir_timer = DEVICE_DT_GET(DT_ALIAS(ir_timer));

static struct gpio_callback ir_cb;
static struct k_timer gap_timer;

/* Frame being captured (interrupt context only) */
static struct ir_frame cur;
static uint32_t last_edge_us;
static bool in_frame;
static atomic_t edge_count;

K_MSGQ_DEFINE(ir_frame_q, sizeof(struct ir_frame), 4, 4);

static void ir_edge_isr(const struct device *port, struct gpio_callback *cb,
			gpio_port_pins_t pins)
{
	uint32_t now;
	int level;

	ARG_UNUSED(port);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);

	atomic_inc(&edge_count);
	counter_get_value(ir_timer, &now);
	level = gpio_pin_get_dt(&ir_pin); /* 1 = mark (carrier present) */

	if (!in_frame) {
		/* A frame always starts with the start of a mark */
		if (level != 1) {
			return;
		}
		in_frame = true;
		cur.start_us = now;
		cur.count = 0;
		cur.overflow = false;
	} else if (cur.count < IR_FRAME_MAX_EDGES) {
		uint32_t d = now - last_edge_us; /* wraps correctly on 32 bits */

		cur.us[cur.count++] = (d > UINT16_MAX) ? UINT16_MAX : (uint16_t)d;
	} else {
		cur.overflow = true;
	}

	last_edge_us = now;
	k_timer_start(&gap_timer, K_MSEC(IR_FRAME_GAP_MS), K_NO_WAIT);
}

static void gap_expired(struct k_timer *t)
{
	unsigned int key = irq_lock();

	ARG_UNUSED(t);

	if (in_frame) {
		in_frame = false;
		/* Ignore glitches (a real frame has at least a few edges) */
		if (cur.count >= 3) {
			(void)k_msgq_put(&ir_frame_q, &cur, K_NO_WAIT);
		}
	}
	irq_unlock(key);
}

int ir_rx_init(void)
{
	int err;

	if (!gpio_is_ready_dt(&ir_pin) || !device_is_ready(ir_timer)) {
		return -ENODEV;
	}

	/* Edge durations are stored directly as counter ticks: require 1 MHz */
	if (counter_get_frequency(ir_timer) != 1000000U) {
		return -EINVAL;
	}

	err = counter_start(ir_timer);
	if (err) {
		return err;
	}

	k_timer_init(&gap_timer, gap_expired, NULL);

	err = gpio_pin_configure_dt(&ir_pin, GPIO_INPUT);
	if (err) {
		return err;
	}

	gpio_init_callback(&ir_cb, ir_edge_isr, BIT(ir_pin.pin));
	err = gpio_add_callback_dt(&ir_pin, &ir_cb);
	if (err) {
		return err;
	}

	return gpio_pin_interrupt_configure_dt(&ir_pin, GPIO_INT_EDGE_BOTH);
}

uint32_t ir_rx_edge_count(void)
{
	return (uint32_t)atomic_get(&edge_count);
}

int ir_rx_level(void)
{
	return gpio_pin_get_dt(&ir_pin);
}

int ir_rx_get_frame(struct ir_frame *frame, k_timeout_t timeout)
{
	return k_msgq_get(&ir_frame_q, frame, timeout);
}

/*
 * Trapdoor: step 2 (IR send) + step 3 (angle, see angle.c and shell_cmds.c).
 *
 * Epson remote (IRrecMain on D0)  ->  Lumene screen (IRemeMain on D2)
 *   Up   -> Lumene UP
 *   Down -> Lumene DOWN
 *   Esc  -> Lumene STOP
 *
 * The XIAO sends to the screen only once the Epson button is released
 * (SEND_AFTER_SILENCE_MS of IR silence), so the remote's frames never collide
 * with ours. Every received frame is printed on the USB serial console, with
 * the silence since the end of the previous frame.
 *
 * Green LED: frame received. Blue LED: transmitting.
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>

#include "ir_rx.h"
#include "ir_tx.h"
#include "ir_decode.h"
#include "lumene.h"
#include "epson.h"
#include "angle.h"

/* A held Epson button repeats its frame every ~110 ms: frames of the same
 * command closer than this are treated as "still held" and ignored.
 */
#define HOLD_WINDOW_US 400000U

/* Wait for this much IR silence (Epson button released) before sending to
 * the screen, otherwise the remote's frames collide with ours.
 */
#define SEND_AFTER_SILENCE_MS 150

/* Diagnostic: at boot, send DOWN / STOP / UP to the screen without any
 * remote, to check that the screen receives the XIAO. 0 to disable.
 */
#define DIAG_SCREEN_TEST 0

static const struct gpio_dt_spec led_rx = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec led_tx = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);

static void print_raw(const struct ir_frame *f)
{
	printk("  raw (%u durations%s, us, +mark -space):\n  ", f->count,
	       f->overflow ? ", TRUNCATED" : "");
	for (int i = 0; i < f->count; i++) {
		printk("%c%u", (i % 2 == 0) ? '+' : '-', f->us[i]);
		printk((i % 8 == 7) ? "\n  " : " ");
	}
	printk("\n");
}

static uint32_t frame_duration_us(const struct ir_frame *f)
{
	uint32_t total = 0;

	for (int i = 0; i < f->count; i++) {
		total += f->us[i];
	}
	return total;
}

static void send_to_screen(uint32_t code)
{
	int err;

	gpio_pin_set_dt(&led_tx, 1);
	err = lumene_send(code);
	gpio_pin_set_dt(&led_tx, 0);

	if (err) {
		printk("  -> Lumene %s: send FAILED (%d)\n", lumene_name(code), err);
	} else {
		printk("  -> sent Lumene %s (0x%08X) x%d\n", lumene_name(code), code,
		       LUMENE_REPEATS);
	}
}

/* Lumene code for an Epson command, or 0 if the button is not used */
static uint32_t epson_to_lumene(uint8_t cmd)
{
	switch (cmd) {
	case EPSON_CMD_UP:
		return LUMENE_UP;
	case EPSON_CMD_DOWN:
		return LUMENE_DOWN;
	case EPSON_CMD_ESC:
		return LUMENE_STOP;
	default:
		return 0;
	}
}

#if DIAG_SCREEN_TEST
static void screen_test(void)
{
	printk("[diag] screen test in 8 s: point the IR LED at the screen\n");
	k_sleep(K_SECONDS(8));
	printk("[diag] screen test: DOWN\n");
	send_to_screen(LUMENE_DOWN);
	k_sleep(K_SECONDS(4));
	printk("[diag] screen test: STOP\n");
	send_to_screen(LUMENE_STOP);
	k_sleep(K_SECONDS(3));
	printk("[diag] screen test: UP\n");
	send_to_screen(LUMENE_UP);
	printk("[diag] screen test done\n");
}
#endif

int main(void)
{
	static struct ir_frame frame;
	struct ir_code code;
	uint32_t lumene;
	uint32_t prev_end_us = 0;
	uint32_t last_epson_us = 0;
	int last_epson_cmd = -1;
	uint32_t n = 0;
	uint32_t pending = 0;     /* Lumene code waiting for the remote to be released */
	int64_t last_rx_ms = 0;   /* uptime of the last received frame */
	int err;

	gpio_pin_configure_dt(&led_rx, GPIO_OUTPUT_INACTIVE);
	gpio_pin_configure_dt(&led_tx, GPIO_OUTPUT_INACTIVE);

	err = ir_rx_init();
	if (err) {
		printk("IR receiver init failed: %d\n", err);
		return 0;
	}
	err = ir_tx_init();
	if (err) {
		printk("IR transmitter init failed: %d\n", err);
		return 0;
	}
	err = angle_init();
	if (err) {
		printk("IMU init failed: %d (angle unavailable)\n", err);
	}

	/* Give the host time to open the USB serial port */
	k_sleep(K_SECONDS(2));
	printk("\n=== Trapdoor step 2: Epson remote -> Lumene screen ===\n");
	printk("Epson Up/Down/Esc -> Lumene UP/DOWN/STOP (emitter on D2)\n");
	printk("Step 3: type 'help', 'angle watch', 'cal zero', 'cal open'\n\n");

#if DIAG_SCREEN_TEST
	screen_test();
	/* Drop the echoes of our own frames */
	while (ir_rx_get_frame(&frame, K_MSEC(100)) == 0) {
	}
#endif

	while (1) {
		if (pending && (k_uptime_get() - last_rx_ms) >= SEND_AFTER_SILENCE_MS) {
			send_to_screen(pending);
			pending = 0;
			/* Drop the echoes of our own frames */
			while (ir_rx_get_frame(&frame, K_MSEC(50)) == 0) {
			}
		}

		if (ir_rx_get_frame(&frame, K_MSEC(20)) != 0) {
			continue;
		}
		last_rx_ms = k_uptime_get();
		n++;
		gpio_pin_set_dt(&led_rx, 1);

		uint32_t gap_ms = (frame.start_us - prev_end_us) / 1000U;

		prev_end_us = frame.start_us + frame_duration_us(&frame);

		if (lumene_decode(&frame, &lumene) == 0) {
			printk("#%u Lumene %s (0x%08X)  [gap %u ms]\n", n,
			       lumene_name(lumene), lumene, gap_ms);
		} else {
			switch (ir_decode(&frame, &code)) {
			case IR_PROTO_NEC_EXT:
			case IR_PROTO_NEC: {
				bool held = (code.command == last_epson_cmd) &&
					    (frame.start_us - last_epson_us < HOLD_WINDOW_US);

				printk("#%u %s addr=0x%04X cmd=0x%02X%s  [gap %u ms]\n", n,
				       ir_proto_name(code.proto), code.address, code.command,
				       held ? " (held, ignored)" : "", gap_ms);
				last_epson_cmd = code.command;
				last_epson_us = frame.start_us;

				if (code.address == EPSON_ADDRESS && !held) {
					pending = epson_to_lumene(code.command);
					if (pending) {
						printk("  (waiting for the button to be released)\n");
					} else {
						printk("  (Epson button not used)\n");
					}
				}
				break;
			}
			case IR_PROTO_NEC_REPEAT:
				printk("#%u NEC-repeat (ignored)\n", n);
				break;
			default:
				printk("#%u unknown protocol  [gap %u ms]\n", n, gap_ms);
				print_raw(&frame);
				break;
			}
		}

		gpio_pin_set_dt(&led_rx, 0);
	}

	return 0;
}

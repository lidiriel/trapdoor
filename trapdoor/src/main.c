/*
 * Trapdoor: step 1, IR receive.
 *
 * Decodes the frames received on IRrecMain (VS1838B on D0) and prints them
 * on the USB serial console:
 *   - NEC frames (Epson remote): protocol, address, command
 *   - any other frame (e.g. Lumene remote): raw mark/space durations, to be
 *     analysed and replayed in step 2
 *
 * The green LED flashes on each received frame.
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>

#include "ir_rx.h"
#include "ir_decode.h"

static const struct gpio_dt_spec led_rx = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);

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

int main(void)
{
	static struct ir_frame frame;
	struct ir_code code;
	uint32_t n = 0;
	int err;

	gpio_pin_configure_dt(&led_rx, GPIO_OUTPUT_INACTIVE);

	err = ir_rx_init();
	if (err) {
		printk("IR receiver init failed: %d\n", err);
		return 0;
	}

	/* Give the host time to open the USB serial port */
	k_sleep(K_SECONDS(2));
	printk("\n=== Trapdoor step 1: IR receive (VS1838B on D0) ===\n");
	printk("Press buttons on the Epson and Lumene remotes...\n\n");

	while (1) {
		if (ir_rx_get_frame(&frame, K_FOREVER) != 0) {
			continue;
		}
		n++;
		gpio_pin_set_dt(&led_rx, 1);

		switch (ir_decode(&frame, &code)) {
		case IR_PROTO_NEC:
		case IR_PROTO_NEC_EXT:
			printk("#%u %s addr=0x%04X cmd=0x%02X (raw=0x%08X)\n", n,
			       ir_proto_name(code.proto), code.address, code.command,
			       code.raw);
			break;
		case IR_PROTO_NEC_REPEAT:
			printk("#%u NEC-repeat (button held)\n", n);
			break;
		default:
			printk("#%u unknown protocol\n", n);
			print_raw(&frame);
			break;
		}

		k_sleep(K_MSEC(30));
		gpio_pin_set_dt(&led_rx, 0);
	}

	return 0;
}

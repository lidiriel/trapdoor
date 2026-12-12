/*
 * Shell commands on the USB serial console (type "help").
 *
 *   angle              print the angle once
 *   angle watch [ms]   print the angle periodically (default 500 ms)
 *   angle stop         stop "angle watch"
 *   cal show           show the calibration state
 *   cal zero           trapdoor closed: record 0 deg (hold still ~1 s)
 *   cal open           trapdoor open: record the open position (hold still ~1 s)
 *   cal clear          erase the calibration
 *   target [deg]       show / set the open target angle (default 60 deg)
 *   filter [ms]        show / set the low-pass filter time constant
 */
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/printk.h>

#include "angle.h"

static const char *cal_name(enum angle_cal_state s)
{
	switch (s) {
	case ANGLE_CAL_FULL:
		return "zero+open";
	case ANGLE_CAL_ZERO:
		return "zero only";
	default:
		return "none (board Z tilt)";
	}
}

static void print_reading(const struct angle_reading *r)
{
	printk("angle %6.1f deg  |g| %5.2f %s  g=(%6.2f %6.2f %6.2f)  cal: %s\n",
	       (double)r->deg, (double)r->g_norm, r->steady ? "steady" : "MOVING",
	       (double)r->g[0], (double)r->g[1], (double)r->g[2], cal_name(r->cal));
}

/* ---------- angle watch ---------- */

static uint32_t watch_ms;
static void watch_fn(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(watch_work, watch_fn);

static void watch_fn(struct k_work *w)
{
	struct angle_reading r;

	ARG_UNUSED(w);
	if (angle_get(&r) == 0) {
		print_reading(&r);
	}
	if (watch_ms) {
		k_work_schedule(&watch_work, K_MSEC(watch_ms));
	}
}

static int cmd_angle(const struct shell *sh, size_t argc, char **argv)
{
	struct angle_reading r;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (angle_get(&r) != 0) {
		shell_error(sh, "no IMU data yet");
		return -EAGAIN;
	}
	print_reading(&r);
	return 0;
}

static int cmd_angle_watch(const struct shell *sh, size_t argc, char **argv)
{
	watch_ms = (argc > 1) ? strtoul(argv[1], NULL, 10) : 500;
	if (watch_ms < 50) {
		watch_ms = 50;
	}
	shell_print(sh, "printing every %u ms, 'angle stop' to stop", watch_ms);
	k_work_reschedule(&watch_work, K_NO_WAIT);
	return 0;
}

static int cmd_angle_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	watch_ms = 0;
	k_work_cancel_delayable(&watch_work);
	shell_print(sh, "stopped");
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(sub_angle,
	SHELL_CMD_ARG(watch, NULL, "print periodically: angle watch [ms]", cmd_angle_watch, 1, 1),
	SHELL_CMD(stop, NULL, "stop angle watch", cmd_angle_stop),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(angle, &sub_angle, "trapdoor angle (once, watch, stop)", cmd_angle);

/* ---------- calibration ---------- */

static void report_cal_error(const struct shell *sh, int err)
{
	switch (err) {
	case -EBUSY:
		shell_error(sh, "board moving: hold it still and retry");
		break;
	case -EINVAL:
		shell_error(sh, "calibrate zero first ('cal zero')");
		break;
	case -ERANGE:
		shell_error(sh, "open position too close to zero (< 10 deg)");
		break;
	default:
		shell_error(sh, "failed (%d)", err);
		break;
	}
}

static int cmd_cal_show(const struct shell *sh, size_t argc, char **argv)
{
	struct angle_reading r;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (angle_get(&r) != 0) {
		shell_error(sh, "no IMU data yet");
		return -EAGAIN;
	}
	shell_print(sh, "calibration: %s", cal_name(r.cal));
	if (r.cal == ANGLE_CAL_FULL) {
		shell_print(sh, "calibrated open position = %.1f deg", (double)r.open_deg);
	}
	shell_print(sh, "open target = %.1f deg", (double)angle_get_open_target());
	shell_print(sh, "filter tau = %u ms", angle_get_filter_ms());
	return 0;
}

static int cmd_cal_zero(const struct shell *sh, size_t argc, char **argv)
{
	int err;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "measuring closed position, hold still...");
	err = angle_cal_zero();
	if (err) {
		report_cal_error(sh, err);
		return err;
	}
	shell_print(sh, "zero saved. Now open the trapdoor and run 'cal open'");
	return 0;
}

static int cmd_cal_open(const struct shell *sh, size_t argc, char **argv)
{
	struct angle_reading r;
	int err;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "measuring open position, hold still...");
	err = angle_cal_open();
	if (err) {
		report_cal_error(sh, err);
		return err;
	}
	angle_get(&r);
	shell_print(sh, "open saved: %.1f deg", (double)r.open_deg);
	return 0;
}

static int cmd_cal_clear(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	angle_cal_clear();
	shell_print(sh, "calibration erased");
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(sub_cal,
	SHELL_CMD(show, NULL, "show calibration", cmd_cal_show),
	SHELL_CMD(zero, NULL, "record closed position (0 deg)", cmd_cal_zero),
	SHELL_CMD(open, NULL, "record open position", cmd_cal_open),
	SHELL_CMD(clear, NULL, "erase calibration", cmd_cal_clear),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(cal, &sub_cal, "angle calibration", NULL);

/* ---------- open target ---------- */

static int cmd_target(const struct shell *sh, size_t argc, char **argv)
{
	if (argc > 1) {
		int err = angle_set_open_target(strtof(argv[1], NULL));

		if (err) {
			shell_error(sh, "target must be between 0 and 90 deg (%d)", err);
			return err;
		}
	}
	shell_print(sh, "open target = %.1f deg", (double)angle_get_open_target());
	return 0;
}
SHELL_CMD_ARG_REGISTER(target, NULL, "open target angle: target [deg]", cmd_target, 1, 1);

/* ---------- filter ---------- */

static int cmd_filter(const struct shell *sh, size_t argc, char **argv)
{
	if (argc > 1) {
		angle_set_filter_ms(strtoul(argv[1], NULL, 10));
	}
	shell_print(sh, "filter tau = %u ms", angle_get_filter_ms());
	return 0;
}
SHELL_CMD_ARG_REGISTER(filter, NULL, "low-pass time constant: filter [ms]", cmd_filter, 1, 1);

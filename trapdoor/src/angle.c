/*
 * Trapdoor angle from the accelerometer. See angle.h.
 */
#include <errno.h>
#include <math.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/printk.h>

#include "angle.h"

#define SAMPLE_PERIOD_MS 20 /* 50 Hz */
#define G_EARTH          9.80665f
#define RAD_TO_DEG       57.29578f
#define CAL_SAMPLES      50 /* ~1 s */

static const struct device *const imu = DEVICE_DT_GET(DT_NODELABEL(lsm6ds3tr_c));

/* Calibration, saved in flash under "trapdoor/cal" */
struct cal_data {
	uint32_t version;
	bool has_zero;
	bool has_open;
	float g_zero[3];
	float g_open[3];
};
#define CAL_VERSION 1

static struct cal_data cal;
static float open_target = ANGLE_OPEN_TARGET_DEFAULT;

/* Derived from the calibration */
static float zero_n[3];   /* normalised gravity at 0 deg */
static float axis_n[3];   /* normalised hinge axis (zero x open) */
static float open_deg;

/* Filter state */
static K_MUTEX_DEFINE(lock);
static float filt[3];
static bool have_sample;
static uint32_t tau_ms = 200;

/* ---------- small vector helpers ---------- */

static float dot(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void cross(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static float norm(const float a[3])
{
	return sqrtf(dot(a, a));
}

static bool normalise(const float a[3], float out[3])
{
	float n = norm(a);

	if (n < 1e-3f) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		out[i] = a[i] / n;
	}
	return true;
}

/* Angle in degrees between the calibrated zero and g, around the hinge axis */
static float signed_angle(const float g[3])
{
	float gn[3];
	float c[3];

	if (!normalise(g, gn)) {
		return 0.0f;
	}
	cross(zero_n, gn, c);
	return atan2f(dot(axis_n, c), dot(zero_n, gn)) * RAD_TO_DEG;
}

static void update_derived(void)
{
	float c[3];

	if (cal.has_zero) {
		normalise(cal.g_zero, zero_n);
	}
	if (cal.has_zero && cal.has_open) {
		cross(cal.g_zero, cal.g_open, c);
		if (normalise(c, axis_n)) {
			open_deg = signed_angle(cal.g_open);
		} else {
			/* zero and open are the same direction: unusable */
			cal.has_open = false;
		}
	}
}

/* ---------- settings (flash) ---------- */

static int cal_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	struct cal_data tmp;

	if (strcmp(name, "target") == 0) {
		float t;

		if (len == sizeof(t) && read_cb(cb_arg, &t, sizeof(t)) == sizeof(t) &&
		    t > 0.0f && t < 90.0f) {
			open_target = t;
		}
		return 0;
	}
	if (strcmp(name, "cal") != 0) {
		return -ENOENT;
	}
	if (len != sizeof(tmp) || read_cb(cb_arg, &tmp, sizeof(tmp)) != sizeof(tmp) ||
	    tmp.version != CAL_VERSION) {
		return 0; /* ignore old or corrupted data */
	}
	cal = tmp;
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(trapdoor, "trapdoor", NULL, cal_set, NULL, NULL);

static int cal_save(void)
{
	cal.version = CAL_VERSION;
	return settings_save_one("trapdoor/cal", &cal, sizeof(cal));
}

/* ---------- sampling thread ---------- */

static int read_accel(float a[3])
{
	struct sensor_value v[3];
	int err = sensor_sample_fetch_chan(imu, SENSOR_CHAN_ACCEL_XYZ);

	if (!err) {
		err = sensor_channel_get(imu, SENSOR_CHAN_ACCEL_XYZ, v);
	}
	if (err) {
		return err;
	}
	for (int i = 0; i < 3; i++) {
		a[i] = (float)sensor_value_to_double(&v[i]);
	}
	return 0;
}

static void angle_thread(void *p1, void *p2, void *p3)
{
	float a[3];
	uint32_t errors = 0;

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (1) {
		k_msleep(SAMPLE_PERIOD_MS);

		if (read_accel(a) != 0) {
			if ((errors++ % 50) == 0) {
				printk("angle: IMU read error\n");
			}
			continue;
		}

		k_mutex_lock(&lock, K_FOREVER);
		if (!have_sample) {
			memcpy(filt, a, sizeof(filt));
			have_sample = true;
		} else {
			/* First-order low-pass: alpha = dt / (tau + dt) */
			float alpha = (float)SAMPLE_PERIOD_MS / (float)(tau_ms + SAMPLE_PERIOD_MS);

			for (int i = 0; i < 3; i++) {
				filt[i] += alpha * (a[i] - filt[i]);
			}
		}
		k_mutex_unlock(&lock);
	}
}

K_THREAD_STACK_DEFINE(angle_stack, 2048);
static struct k_thread angle_tid;

int angle_init(void)
{
	struct sensor_value odr = {.val1 = 104};
	int err;

	if (!device_is_ready(imu)) {
		return -ENODEV;
	}
	/* 104 Hz output data rate (the driver's internal filter follows ODR) */
	err = sensor_attr_set(imu, SENSOR_CHAN_ACCEL_XYZ, SENSOR_ATTR_SAMPLING_FREQUENCY, &odr);
	if (err) {
		return err;
	}

	err = settings_subsys_init();
	if (!err) {
		err = settings_load_subtree("trapdoor");
	}
	if (err) {
		printk("angle: settings unavailable (%d), calibration will not be saved\n", err);
	}
	update_derived();

	k_thread_create(&angle_tid, angle_stack, K_THREAD_STACK_SIZEOF(angle_stack),
			angle_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(5), 0, K_NO_WAIT);
	k_thread_name_set(&angle_tid, "angle");
	return 0;
}

int angle_get(struct angle_reading *r)
{
	float g[3];

	k_mutex_lock(&lock, K_FOREVER);
	if (!have_sample) {
		k_mutex_unlock(&lock);
		return -EAGAIN;
	}
	memcpy(g, filt, sizeof(g));
	k_mutex_unlock(&lock);

	memcpy(r->g, g, sizeof(g));
	r->g_norm = norm(g);
	r->steady = fabsf(r->g_norm - G_EARTH) < 0.05f * G_EARTH;
	r->open_deg = 0.0f;

	if (cal.has_zero && cal.has_open) {
		r->cal = ANGLE_CAL_FULL;
		r->deg = signed_angle(g);
		r->open_deg = open_deg;
	} else if (cal.has_zero) {
		float gn[3];

		r->cal = ANGLE_CAL_ZERO;
		normalise(g, gn);
		r->deg = acosf(CLAMP(dot(zero_n, gn), -1.0f, 1.0f)) * RAD_TO_DEG;
	} else {
		r->cal = ANGLE_CAL_NONE;
		r->deg = acosf(CLAMP(g[2] / (r->g_norm > 0 ? r->g_norm : 1.0f), -1.0f, 1.0f)) *
			 RAD_TO_DEG;
	}
	return 0;
}

static int average_gravity(float out[3])
{
	struct angle_reading r;

	out[0] = out[1] = out[2] = 0.0f;
	for (int n = 0; n < CAL_SAMPLES; n++) {
		k_msleep(SAMPLE_PERIOD_MS);
		if (angle_get(&r) != 0) {
			return -EAGAIN;
		}
		if (!r.steady) {
			return -EBUSY; /* board moving or shaking */
		}
		for (int i = 0; i < 3; i++) {
			out[i] += r.g[i] / CAL_SAMPLES;
		}
	}
	return 0;
}

int angle_cal_zero(void)
{
	float g[3];
	int err = average_gravity(g);

	if (err) {
		return err;
	}
	memcpy(cal.g_zero, g, sizeof(g));
	cal.has_zero = true;
	cal.has_open = false; /* the open point must be (re)measured after the zero */
	update_derived();
	return cal_save();
}

int angle_cal_open(void)
{
	float g[3];
	float gn[3];
	int err;

	if (!cal.has_zero) {
		return -EINVAL; /* calibrate zero first */
	}
	err = average_gravity(g);
	if (err) {
		return err;
	}
	/* Refuse an open position too close to zero (< 10 deg): bad hinge axis */
	normalise(g, gn);
	if (acosf(CLAMP(dot(zero_n, gn), -1.0f, 1.0f)) * RAD_TO_DEG < 10.0f) {
		return -ERANGE;
	}
	memcpy(cal.g_open, g, sizeof(g));
	cal.has_open = true;
	update_derived();
	return cal_save();
}

int angle_cal_clear(void)
{
	memset(&cal, 0, sizeof(cal));
	return cal_save();
}

float angle_get_open_target(void)
{
	return open_target;
}

int angle_set_open_target(float deg)
{
	if (deg <= 0.0f || deg >= 90.0f) {
		return -EINVAL;
	}
	open_target = deg;
	return settings_save_one("trapdoor/target", &open_target, sizeof(open_target));
}

void angle_set_filter_ms(uint32_t ms)
{
	k_mutex_lock(&lock, K_FOREVER);
	tau_ms = ms;
	k_mutex_unlock(&lock);
}

uint32_t angle_get_filter_ms(void)
{
	return tau_ms;
}

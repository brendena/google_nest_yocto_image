/*
 * nest-status: status pages and ring control on the Nest's round display.
 *
 * Draws straight to /dev/fb0. The network page shows the time (once NTP has
 * set the clock), hostname, Wi-Fi network, address and signal, the USB
 * address and uptime, inside a ring coloured by
 * Wi-Fi state (green: connected with an address, amber: associated but no
 * address yet, red: not connected); the system page shows load, memory and
 * kernel. Turning the ring sets the backlight (with a tick from the piezo and
 * an arc showing the level), a short press of the display switches pages, a
 * long press turns the screen off, and any touch turns it back on. The
 * brightness is kept in /data (see nest-data) when that exists.
 *
 * The virtual console is switched to graphics mode so fbcon's cursor, login
 * prompt and blanking stay off the screen; it is switched back on exit.
 *
 * SPDX-License-Identifier: GPL-2.0-only (the font comes from the kernel)
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/wireless.h>

#include "font8x16.h"

#define REFRESH_MS		5000
#define OVERLAY_MS		1500	/* brightness arc stays up this long */
#define LONG_PRESS_MS		1000
#define RING_COUNTS_PER_STEP	540	/* ~24 steps per turn (~13000 counts) */
#define BRIGHTNESS_STEPS	24
#define TICK_HZ			3000
#define TICK_US			4000

/*
 * TWL4030 MADC. Despite the generic driver's label, ADCIN0 is the Nest's
 * battery through a 1:3 divider: stock nlReadBatteryLevel() reads
 * in0_battery_type and computes volts = value * 3 / 1000. On the mainline
 * kernel the same millivolts come from the twl4030-madc IIO device as
 * in_voltageN_input; ADCIN8 is VBUS on both.
 */
#define MADC_DIR		"/sys/class/hwmon/hwmon0/device"
#define BATTERY_ADC		MADC_DIR "/in0_battery_type"
#define VBUS_ADC		MADC_DIR "/in8_vbus"
#define BATTERY_CHANNEL		0
#define VBUS_CHANNEL		8
#define IIO_DIR			"/sys/bus/iio/devices"
#define VBUS_PRESENT_MV		4000

#define STATE_DIR		"/data/nest-status"
#define BRIGHTNESS_FILE		STATE_DIR "/brightness"

#define RING_NAME	"avago-adbs-a330"
#define BUTTON_NAME	"twl4030_pwrbutton"
#define BEEPER_NAME	"pwm-beeper"

#define WHITE	0xffffff
#define GREY	0x9a9a9a
#define DIM	0x303030
#define GREEN	0x3ccf6e
#define AMBER	0xf0b030
#define RED	0xe04848

enum page { PAGE_NETWORK, PAGE_SYSTEM, PAGE_COUNT };

/*
 * The 2.6.37 kernel's input_event: a 32-bit timeval. musl's struct
 * input_event uses a 64-bit time_t on 32-bit ARM and is 24 bytes, so it
 * cannot be used to read or write this kernel's 16-byte events.
 */
struct raw_event {
	uint32_t sec, usec;
	uint16_t type, code;
	int32_t value;
};

struct fb {
	int fd;
	struct fb_var_screeninfo var;
	struct fb_fix_screeninfo fix;
	uint8_t *mem;
	uint32_t *canvas;	/* var.xres x var.yres, already in fb pixel format */
};

struct status {
	char hostname[64];
	char ssid[IW_ESSID_MAX_SIZE + 1];
	char wlan_ip[INET_ADDRSTRLEN];
	char usb_ip[INET_ADDRSTRLEN];
	int signal_dbm;		/* 0 when unknown */
	long uptime;
	double load1;
	long mem_free_kb, mem_total_kb;
	char kernel[80];
	int battery_mv;		/* 0 when unknown */
	int vbus_mv;		/* USB supply */
};

struct backlight {
	char path[300];		/* .../brightness, empty when there is none */
	int max;
};

static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* ---- framebuffer drawing ---- */

static uint32_t pack(const struct fb *fb, uint32_t rgb)
{
	uint32_t r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;

	return (r >> (8 - fb->var.red.length)) << fb->var.red.offset |
	       (g >> (8 - fb->var.green.length)) << fb->var.green.offset |
	       (b >> (8 - fb->var.blue.length)) << fb->var.blue.offset;
}

static int fb_open(struct fb *fb, const char *path)
{
	fb->fd = open(path, O_RDWR);
	if (fb->fd < 0 ||
	    ioctl(fb->fd, FBIOGET_VSCREENINFO, &fb->var) < 0 ||
	    ioctl(fb->fd, FBIOGET_FSCREENINFO, &fb->fix) < 0) {
		perror(path);
		return -1;
	}
	if (fb->var.bits_per_pixel != 32) {
		fprintf(stderr, "%s: %u bpp unsupported (need 32)\n", path,
			fb->var.bits_per_pixel);
		return -1;
	}
	fb->mem = mmap(NULL, fb->fix.line_length * fb->var.yres,
		       PROT_READ | PROT_WRITE, MAP_SHARED, fb->fd, 0);
	fb->canvas = calloc(fb->var.xres * fb->var.yres, sizeof(uint32_t));
	if (fb->mem == MAP_FAILED || !fb->canvas) {
		perror("mmap");
		return -1;
	}
	ioctl(fb->fd, FBIOBLANK, FB_BLANK_UNBLANK);
	return 0;
}

static void fb_flush(const struct fb *fb)
{
	unsigned int y, row = fb->var.xres * sizeof(uint32_t);

	for (y = 0; y < fb->var.yres; y++)
		memcpy(fb->mem + y * fb->fix.line_length,
		       fb->canvas + y * fb->var.xres, row);
}

static void put(const struct fb *fb, int x, int y, uint32_t px)
{
	if (x >= 0 && y >= 0 && x < (int)fb->var.xres && y < (int)fb->var.yres)
		fb->canvas[y * fb->var.xres + x] = px;
}

/*
 * Ring between r_in and r_out. Pixels from 12 o'clock clockwise up to
 * fraction of a turn get rgb, the rest get rest_rgb.
 */
static void arc(const struct fb *fb, int r_in, int r_out, double fraction,
		uint32_t rgb, uint32_t rest_rgb)
{
	int cx = fb->var.xres / 2, cy = fb->var.yres / 2, x, y;
	uint32_t on = pack(fb, rgb), off = pack(fb, rest_rgb);

	for (y = cy - r_out; y <= cy + r_out; y++)
		for (x = cx - r_out; x <= cx + r_out; x++) {
			int dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy;
			double a;

			if (d2 < r_in * r_in || d2 > r_out * r_out)
				continue;
			a = atan2(dx, -dy);	/* 0 at 12 o'clock, clockwise */
			if (a < 0)
				a += 2 * M_PI;
			put(fb, x, y, a <= fraction * 2 * M_PI ? on : off);
		}
}

/* Draw text horizontally centred, with its top edge at y. */
static void text(const struct fb *fb, int y, int scale, uint32_t rgb,
		 const char *s)
{
	uint32_t px = pack(fb, rgb);
	int len = strlen(s), x0, i, row, col, dx, dy;

	x0 = ((int)fb->var.xres - len * FONT_W * scale) / 2;
	for (i = 0; i < len; i++) {
		unsigned char c = s[i];
		const unsigned char *glyph;

		if (c < FONT_FIRST || c > FONT_LAST)
			c = '?';
		glyph = font8x16[c - FONT_FIRST];
		for (row = 0; row < FONT_H; row++)
			for (col = 0; col < FONT_W; col++) {
				if (!(glyph[row] & (0x80 >> col)))
					continue;
				for (dy = 0; dy < scale; dy++)
					for (dx = 0; dx < scale; dx++)
						put(fb, x0 + (i * FONT_W + col) * scale + dx,
						    y + row * scale + dy, px);
			}
	}
}

/* Fit s into max characters, ending in "..." when it is cut. */
static void fit(char *dst, size_t size, const char *s, int max)
{
	if ((int)strlen(s) <= max)
		snprintf(dst, size, "%s", s);
	else
		snprintf(dst, size, "%.*s...", max - 3, s);
}

/* ---- status gathering ---- */

/* Local time formatted with fmt, or "" while the clock is unset (pre-NTP). */
static void clock_text(char *out, size_t size, const char *fmt)
{
	time_t now = time(NULL);
	struct tm tm;

	out[0] = '\0';
	if (localtime_r(&now, &tm) && tm.tm_year + 1900 >= 2024)
		strftime(out, size, fmt, &tm);
}

static int ipv4(int sock, const char *ifname, char *out)
{
	struct ifreq ifr;

	memset(&ifr, 0, sizeof(ifr));
	strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
	ifr.ifr_addr.sa_family = AF_INET;
	if (ioctl(sock, SIOCGIFADDR, &ifr) < 0) {
		out[0] = '\0';
		return -1;
	}
	inet_ntop(AF_INET, &((struct sockaddr_in *)&ifr.ifr_addr)->sin_addr,
		  out, INET_ADDRSTRLEN);
	return 0;
}

static void ssid(int sock, const char *ifname, char *out)
{
	struct iwreq wrq;

	memset(&wrq, 0, sizeof(wrq));
	strncpy(wrq.ifr_name, ifname, IFNAMSIZ - 1);
	memset(out, 0, IW_ESSID_MAX_SIZE + 1);
	wrq.u.essid.pointer = out;
	wrq.u.essid.length = IW_ESSID_MAX_SIZE + 1;
	if (ioctl(sock, SIOCGIWESSID, &wrq) < 0)
		out[0] = '\0';
}

/* Signal level from /proc/net/wireless, in dBm; 0 when unknown. */
static int signal_dbm(const char *ifname)
{
	char line[256], name[IFNAMSIZ + 2];
	float link, level;
	int dbm = 0;
	FILE *f = fopen("/proc/net/wireless", "r");

	if (!f)
		return 0;
	snprintf(name, sizeof(name), "%s:", ifname);
	while (fgets(line, sizeof(line), f)) {
		char ifn[IFNAMSIZ + 2];
		unsigned int st;

		if (sscanf(line, " %17s %x %f %f", ifn, &st, &link, &level) == 4 &&
		    strcmp(ifn, name) == 0 && level < 0)
			dbm = (int)level;
	}
	fclose(f);
	return dbm;
}

static long meminfo_kb(const char *key)
{
	char line[128];
	long kb = 0;
	size_t len = strlen(key);
	FILE *f = fopen("/proc/meminfo", "r");

	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f))
		if (strncmp(line, key, len) == 0 && line[len] == ':') {
			kb = strtol(line + len + 1, NULL, 10);
			break;
		}
	fclose(f);
	return kb;
}

static int read_int(const char *path)
{
	int v = 0;
	FILE *f = fopen(path, "r");

	if (f) {
		if (fscanf(f, "%d", &v) != 1)
			v = 0;
		fclose(f);
	}
	return v;
}

/* IIO directory of the TWL4030 MADC (mainline), empty when there is none. */
static char madc_iio[64];

static void madc_find(void)
{
	DIR *d = opendir(IIO_DIR);
	struct dirent *e;
	char path[300], name[64];
	FILE *f;

	if (!d)
		return;
	while (!madc_iio[0] && (e = readdir(d))) {
		if (e->d_name[0] == '.')
			continue;
		snprintf(path, sizeof(path), IIO_DIR "/%s/name", e->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fgets(name, sizeof(name), f) && strstr(name, "madc"))
			snprintf(madc_iio, sizeof(madc_iio), IIO_DIR "/%s", e->d_name);
		fclose(f);
	}
	closedir(d);
}

/* Millivolts at a MADC input: stock's hwmon file, else mainline's IIO. */
static int madc_mv(const char *hwmon, int channel)
{
	char path[96];

	if (access(hwmon, R_OK) == 0 || !madc_iio[0])
		return read_int(hwmon);
	snprintf(path, sizeof(path), "%s/in_voltage%d_input", madc_iio, channel);
	return read_int(path);
}

/*
 * Rough charge left from battery voltage, using a typical Li-ion resting
 * curve. Only an estimate: voltage sags under load and rises while charging.
 */
static int battery_percent(int mv)
{
	static const int curve[][2] = {
		{ 3450, 0 }, { 3680, 10 }, { 3740, 20 }, { 3770, 30 }, { 3790, 40 },
		{ 3820, 50 }, { 3870, 60 }, { 3920, 70 }, { 3980, 80 }, { 4060, 90 },
		{ 4200, 100 },
	};
	int n = sizeof(curve) / sizeof(curve[0]), i;

	if (mv <= curve[0][0])
		return 0;
	for (i = 1; i < n; i++)
		if (mv <= curve[i][0])
			return curve[i - 1][1] + (mv - curve[i - 1][0]) *
			       (curve[i][1] - curve[i - 1][1]) /
			       (curve[i][0] - curve[i - 1][0]);
	return 100;
}

static uint32_t battery_colour(int mv)
{
	return mv >= 3800 ? GREEN : mv >= 3600 ? AMBER : RED;
}

static void gather(int sock, struct status *st)
{
	struct utsname un;
	FILE *f;
	double up = 0;

	if (gethostname(st->hostname, sizeof(st->hostname)) < 0)
		strcpy(st->hostname, "nest");
	st->hostname[sizeof(st->hostname) - 1] = '\0';
	ssid(sock, "wlan0", st->ssid);
	ipv4(sock, "wlan0", st->wlan_ip);
	ipv4(sock, "usb0", st->usb_ip);
	st->signal_dbm = st->ssid[0] ? signal_dbm("wlan0") : 0;

	f = fopen("/proc/uptime", "r");
	if (f) {
		if (fscanf(f, "%lf", &up) != 1)
			up = 0;
		fclose(f);
	}
	st->uptime = (long)up;

	st->load1 = 0;
	f = fopen("/proc/loadavg", "r");
	if (f) {
		if (fscanf(f, "%lf", &st->load1) != 1)
			st->load1 = 0;
		fclose(f);
	}
	st->mem_total_kb = meminfo_kb("MemTotal");
	st->mem_free_kb = meminfo_kb("MemFree") + meminfo_kb("Buffers") +
			  meminfo_kb("Cached");

	st->battery_mv = madc_mv(BATTERY_ADC, BATTERY_CHANNEL) * 3;
	st->vbus_mv = madc_mv(VBUS_ADC, VBUS_CHANNEL);

	if (uname(&un) == 0)
		snprintf(st->kernel, sizeof(st->kernel), "Linux %s", un.release);
	else
		st->kernel[0] = '\0';
}

/* ---- backlight, input and piezo ---- */

static void backlight_find(struct backlight *bl)
{
	DIR *d = opendir("/sys/class/backlight");
	struct dirent *e;
	char path[300];
	FILE *f;

	bl->path[0] = '\0';
	bl->max = 0;
	if (!d)
		return;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.')
			continue;
		snprintf(path, sizeof(path), "/sys/class/backlight/%s/max_brightness",
			 e->d_name);
		f = fopen(path, "r");
		if (f) {
			if (fscanf(f, "%d", &bl->max) == 1 && bl->max > 0)
				snprintf(bl->path, sizeof(bl->path),
					 "/sys/class/backlight/%s/brightness", e->d_name);
			fclose(f);
		}
		if (bl->path[0])
			break;
	}
	closedir(d);
}

static int backlight_get(const struct backlight *bl)
{
	int level = -1;
	FILE *f = bl->path[0] ? fopen(bl->path, "r") : NULL;

	if (f) {
		if (fscanf(f, "%d", &level) != 1)
			level = -1;
		fclose(f);
	}
	return level;
}

static void backlight_set(const struct backlight *bl, int level)
{
	FILE *f = bl->path[0] ? fopen(bl->path, "w") : NULL;

	if (f) {
		fprintf(f, "%d\n", level);
		fclose(f);
	}
}

/* Saved brightness step, or -1 when there is none (no /data, first run). */
static int step_load(void)
{
	int step = -1;
	FILE *f = fopen(BRIGHTNESS_FILE, "r");

	if (f) {
		if (fscanf(f, "%d", &step) != 1 || step < 1 || step > BRIGHTNESS_STEPS)
			step = -1;
		fclose(f);
	}
	return step;
}

static void step_save(int step)
{
	FILE *f;

	mkdir(STATE_DIR, 0755);
	f = fopen(BRIGHTNESS_FILE ".tmp", "w");
	if (!f)
		return;	/* no /data: nothing to persist to */
	fprintf(f, "%d\n", step);
	if (fclose(f) == 0)
		rename(BRIGHTNESS_FILE ".tmp", BRIGHTNESS_FILE);
}

/* Open the /dev/input/event* device whose name is name; -1 if none. */
static int input_open(const char *name, int flags)
{
	char path[32], dev_name[64];
	int i, fd;

	for (i = 0; i < 16; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		fd = open(path, flags);
		if (fd < 0)
			continue;
		memset(dev_name, 0, sizeof(dev_name));
		if (ioctl(fd, EVIOCGNAME(sizeof(dev_name) - 1), dev_name) >= 0 &&
		    strcmp(dev_name, name) == 0)
			return fd;
		close(fd);
	}
	fprintf(stderr, "no input device named %s\n", name);
	return -1;
}

static void beep(int fd, int hz)
{
	struct raw_event ev = { 0, 0, EV_SND, SND_TONE, hz };

	if (fd >= 0 && write(fd, &ev, sizeof(ev)) < 0)
		perror("beeper");
}

static void tick(int fd)
{
	beep(fd, TICK_HZ);
	usleep(TICK_US);
	beep(fd, 0);
}

/* ---- pages ---- */

static void draw_network(const struct fb *fb, const struct status *st)
{
	char line[64], name[40];
	uint32_t state, level;

	if (st->ssid[0] && st->wlan_ip[0])
		state = GREEN;
	else if (st->ssid[0])
		state = AMBER;
	else
		state = RED;
	arc(fb, 152, 157, 1.0, state, state);

	clock_text(line, sizeof(line), "%H:%M");
	text(fb, 28, 1, GREY, line);

	fit(name, sizeof(name), st->hostname, 12);
	text(fb, 52, 2, WHITE, name);

	if (st->ssid[0]) {
		fit(name, sizeof(name), st->ssid, 28);
		text(fb, 100, 1, GREY, name);
		text(fb, 122, 2, st->wlan_ip[0] ? WHITE : AMBER,
		     st->wlan_ip[0] ? st->wlan_ip : "no address");
		if (st->signal_dbm) {
			level = st->signal_dbm >= -60 ? GREEN :
				st->signal_dbm >= -75 ? AMBER : RED;
			snprintf(line, sizeof(line), "%d dBm", st->signal_dbm);
			text(fb, 162, 1, level, line);
		}
	} else {
		text(fb, 100, 1, GREY, "Wi-Fi");
		text(fb, 122, 2, RED, "offline");
	}

	snprintf(line, sizeof(line), "USB %s", st->usb_ip[0] ? st->usb_ip : "-");
	text(fb, 196, 1, GREY, line);

	if (st->uptime >= 86400)
		snprintf(line, sizeof(line), "up %ldd %ldh", st->uptime / 86400,
			 st->uptime % 86400 / 3600);
	else
		snprintf(line, sizeof(line), "up %ldh %02ldm", st->uptime / 3600,
			 st->uptime % 3600 / 60);
	text(fb, 222, 1, GREY, line);

	if (st->battery_mv) {
		snprintf(line, sizeof(line), "%d.%02d V%s", st->battery_mv / 1000,
			 st->battery_mv % 1000 / 10,
			 st->vbus_mv >= VBUS_PRESENT_MV ? " USB" : "");
		text(fb, 244, 1, battery_colour(st->battery_mv), line);
	}
}

static void draw_system(const struct fb *fb, const struct status *st)
{
	char line[64];

	arc(fb, 152, 157, 1.0, GREY, GREY);
	text(fb, 52, 2, WHITE, "system");

	snprintf(line, sizeof(line), "load %.2f", st->load1);
	text(fb, 98, 2, WHITE, line);

	if (st->battery_mv) {
		snprintf(line, sizeof(line), "battery %d.%02d V ~%d%%%s",
			 st->battery_mv / 1000, st->battery_mv % 1000 / 10,
			 battery_percent(st->battery_mv),
			 st->vbus_mv >= VBUS_PRESENT_MV ? " USB" : "");
		text(fb, 140, 1, battery_colour(st->battery_mv), line);
	}

	snprintf(line, sizeof(line), "%ld / %ld MB free", st->mem_free_kb / 1024,
		 st->mem_total_kb / 1024);
	text(fb, 162, 1, GREY, line);

	text(fb, 184, 1, GREY, st->kernel);

	if (st->uptime >= 86400)
		snprintf(line, sizeof(line), "up %ldd %ldh", st->uptime / 86400,
			 st->uptime % 86400 / 3600);
	else
		snprintf(line, sizeof(line), "up %ldh %02ldm", st->uptime / 3600,
			 st->uptime % 3600 / 60);
	text(fb, 206, 1, GREY, line);

	clock_text(line, sizeof(line), "%a %d %b %Y");
	text(fb, 228, 1, GREY, line);
}

static void draw_brightness(const struct fb *fb, int step)
{
	char line[16];

	arc(fb, 146, 157, (double)step / BRIGHTNESS_STEPS, WHITE, DIM);
	snprintf(line, sizeof(line), "%d%%", step * 100 / BRIGHTNESS_STEPS);
	text(fb, 120, 4, WHITE, line);
	text(fb, 196, 1, GREY, "brightness");
}

static void render(const struct fb *fb, const struct status *st,
		   enum page page, int overlay_step)
{
	memset(fb->canvas, 0, fb->var.xres * fb->var.yres * sizeof(uint32_t));
	if (overlay_step >= 0)
		draw_brightness(fb, overlay_step);
	else if (page == PAGE_SYSTEM)
		draw_system(fb, st);
	else
		draw_network(fb, st);
	fb_flush(fb);
}

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/fb0";
	struct fb fb;
	struct status st;
	struct backlight bl;
	struct pollfd pfd[2];
	enum page page = PAGE_NETWORK;
	long long next_refresh = 0, overlay_until = 0, pressed_at = -1, t;
	int sock, tty, ring, button, beeper, step, saved_step, ring_acc = 0;
	int screen_on = 1, swallow_release = 0, dirty = 1, level;

	if (fb_open(&fb, dev) < 0)
		return 1;
	sock = socket(AF_INET, SOCK_DGRAM, 0);
	if (sock < 0) {
		perror("socket");
		return 1;
	}

	/* Keep fbcon (cursor, getty on tty1, blanking) off the screen. */
	tty = open("/dev/tty0", O_RDWR);
	if (tty >= 0 && ioctl(tty, KDSETMODE, KD_GRAPHICS) < 0)
		perror("KDSETMODE");

	ring = input_open(RING_NAME, O_RDONLY | O_NONBLOCK);
	button = input_open(BUTTON_NAME, O_RDONLY | O_NONBLOCK);
	beeper = input_open(BEEPER_NAME, O_WRONLY);

	backlight_find(&bl);
	madc_find();
	level = backlight_get(&bl);
	step = bl.max > 0 && level >= 0 ?
	       (level * BRIGHTNESS_STEPS + bl.max / 2) / bl.max : BRIGHTNESS_STEPS;
	if (step < 1)
		step = 1;
	saved_step = step_load();
	if (saved_step > 0 && saved_step != step) {
		step = saved_step;
		backlight_set(&bl, step * bl.max / BRIGHTNESS_STEPS);
	}

	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);

	pfd[0].fd = ring;
	pfd[0].events = POLLIN;
	pfd[1].fd = button;
	pfd[1].events = POLLIN;

	while (!stop) {
		struct raw_event ev;
		long long wait;

		t = now_ms();
		if (t >= next_refresh) {
			gather(sock, &st);
			next_refresh = t + REFRESH_MS;
			dirty = 1;
		}
		if (overlay_until && t >= overlay_until) {
			overlay_until = 0;
			dirty = 1;
			/* Save once the ring has settled, not on every step. */
			if (step != saved_step) {
				step_save(step);
				saved_step = step;
			}
		}
		if (dirty && screen_on) {
			render(&fb, &st, page, overlay_until ? step : -1);
			dirty = 0;
		}

		wait = next_refresh - t;
		if (overlay_until && overlay_until - t < wait)
			wait = overlay_until - t;
		if (poll(pfd, 2, wait < 0 ? 0 : (int)wait) <= 0)
			continue;

		while (ring >= 0 && read(ring, &ev, sizeof(ev)) == sizeof(ev)) {
			if (ev.type != EV_REL || ev.code != REL_X)
				continue;
			if (!screen_on) {
				screen_on = 1;
				backlight_set(&bl, step * bl.max / BRIGHTNESS_STEPS);
				ring_acc = 0;
				dirty = 1;
				continue;
			}
			/* Clockwise reads negative; make it brighter. */
			ring_acc -= ev.value;
			while (ring_acc >= RING_COUNTS_PER_STEP ||
			       ring_acc <= -RING_COUNTS_PER_STEP) {
				int dir = ring_acc > 0 ? 1 : -1;

				ring_acc -= dir * RING_COUNTS_PER_STEP;
				if (step + dir < 1 || step + dir > BRIGHTNESS_STEPS)
					continue;
				step += dir;
				backlight_set(&bl, step * bl.max / BRIGHTNESS_STEPS);
				tick(beeper);
				overlay_until = now_ms() + OVERLAY_MS;
				dirty = 1;
			}
		}

		while (button >= 0 && read(button, &ev, sizeof(ev)) == sizeof(ev)) {
			if (ev.type != EV_KEY || ev.code != KEY_POWER)
				continue;
			t = now_ms();
			if (ev.value == 1) {
				pressed_at = t;
				if (!screen_on) {
					/* Wake on press; ignore its release. */
					screen_on = 1;
					swallow_release = 1;
					backlight_set(&bl, step * bl.max / BRIGHTNESS_STEPS);
					dirty = 1;
				}
			} else if (ev.value == 0 && pressed_at >= 0) {
				if (swallow_release) {
					swallow_release = 0;
				} else if (t - pressed_at >= LONG_PRESS_MS) {
					screen_on = 0;
					overlay_until = 0;
					memset(fb.canvas, 0, fb.var.xres * fb.var.yres * 4);
					fb_flush(&fb);
					backlight_set(&bl, 0);
				} else {
					page = (page + 1) % PAGE_COUNT;
					overlay_until = 0;
					tick(beeper);
					dirty = 1;
				}
				pressed_at = -1;
			}
		}
	}

	if (!screen_on)
		backlight_set(&bl, step * bl.max / BRIGHTNESS_STEPS);
	if (tty >= 0)
		ioctl(tty, KDSETMODE, KD_TEXT);
	return 0;
}

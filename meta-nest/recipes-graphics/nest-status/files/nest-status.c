/*
 * nest-status: show the Nest's network status on its round 320x320 display.
 *
 * Draws straight to /dev/fb0 every few seconds: hostname, Wi-Fi network,
 * address and signal, the USB address and uptime, inside a ring coloured by
 * Wi-Fi state (green: connected with an address, amber: associated but no
 * address yet, red: not connected). The virtual console is switched to
 * graphics mode so fbcon's cursor, login prompt and blanking stay off the
 * screen; it is switched back on exit.
 *
 * SPDX-License-Identifier: GPL-2.0-only (the font comes from the kernel)
 */

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <linux/wireless.h>

#include "font8x16.h"

#define REFRESH_SECONDS	5

#define WHITE	0xffffff
#define GREY	0x9a9a9a
#define GREEN	0x3ccf6e
#define AMBER	0xf0b030
#define RED	0xe04848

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
};

static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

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

static void ring(const struct fb *fb, int r_in, int r_out, uint32_t rgb)
{
	int cx = fb->var.xres / 2, cy = fb->var.yres / 2, x, y;
	uint32_t px = pack(fb, rgb);

	for (y = 0; y < (int)fb->var.yres; y++)
		for (x = 0; x < (int)fb->var.xres; x++) {
			int d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
			if (d2 >= r_in * r_in && d2 <= r_out * r_out)
				put(fb, x, y, px);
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

static void gather(int sock, struct status *st)
{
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
}

/* Fit s into max characters, ending in "..." when it is cut. */
static void fit(char *dst, size_t size, const char *s, int max)
{
	if ((int)strlen(s) <= max)
		snprintf(dst, size, "%s", s);
	else
		snprintf(dst, size, "%.*s...", max - 3, s);
}

static void render(const struct fb *fb, const struct status *st)
{
	char line[64], name[40];
	uint32_t state, level;

	memset(fb->canvas, 0, fb->var.xres * fb->var.yres * sizeof(uint32_t));

	if (st->ssid[0] && st->wlan_ip[0])
		state = GREEN;
	else if (st->ssid[0])
		state = AMBER;
	else
		state = RED;
	ring(fb, 152, 157, state);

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

	fb_flush(fb);
}

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/fb0";
	struct fb fb;
	struct status st;
	int sock, tty;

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

	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);

	while (!stop) {
		gather(sock, &st);
		render(&fb, &st);
		sleep(REFRESH_SECONDS);
	}

	if (tty >= 0)
		ioctl(tty, KDSETMODE, KD_TEXT);
	return 0;
}

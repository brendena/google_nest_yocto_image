/*
 * Bring-up probe for the Nest's GPMC/NAND. Read-only towards the flash:
 * the only NAND commands it can send are RESET (0xff), READ STATUS (0x70)
 * and READ ID (0x90), none of which change flash contents. Register writes
 * are limited to the pad config and GPMC config/CS0 config ranges.
 *
 *   gpmcprobe dump              GPMC config + CS0 registers, gpmc_d pads
 *   gpmcprobe uboot             program CS0 the way u-boot does (M_NAND_*)
 *   gpmcprobe id                RESET, STATUS, READ ID on CS0 (16-bit)
 *   gpmcprobe pad OFF VAL       write a 16-bit padconf (0x48002030..)
 *   gpmcprobe pads              print every padconf as "0xADDR 0xVAL"
 *
 * Build with the Yocto cross compiler (any target recipe's sysroot), e.g.
 *   arm-poky-linux-musleabi-gcc --sysroot=<recipe-sysroot> -march=armv7-a \
 *       -mfpu=neon -mfloat-abi=hard -O2 -static -o gpmcprobe gpmcprobe.c
 * and copy it over: cat gpmcprobe | ssh root@192.168.7.2 'cat > /tmp/gpmcprobe'
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define GPMC_BASE	0x6e000000u
#define PAD_BASE	0x48002000u

static volatile uint8_t *gpmc, *pad;

static uint32_t rd32(volatile uint8_t *b, unsigned off) { return *(volatile uint32_t *)(b + off); }
static void wr32(volatile uint8_t *b, unsigned off, uint32_t v) { *(volatile uint32_t *)(b + off) = v; }

static void *map(int fd, uint32_t base)
{
	void *p = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, base);
	if (p == MAP_FAILED) { perror("mmap"); exit(1); }
	return p;
}

static void sleep_us(long us)
{
	struct timespec ts = { us / 1000000, (us % 1000000) * 1000 };
	nanosleep(&ts, NULL);
}

static void dump(void)
{
	printf("GPMC_SYSCONFIG 0x%08x  IRQSTATUS 0x%08x  CONFIG 0x%08x  STATUS 0x%08x\n",
	       rd32(gpmc, 0x10), rd32(gpmc, 0x18), rd32(gpmc, 0x50), rd32(gpmc, 0x54));
	for (int i = 0; i < 7; i++)
		printf("CS0 CONFIG%d 0x%08x\n", i + 1, rd32(gpmc, 0x60 + 4 * i));
	printf("PREFETCH_CONFIG1 0x%08x CONTROL 0x%08x STATUS 0x%08x\n",
	       rd32(gpmc, 0x1e0), rd32(gpmc, 0x1ec), rd32(gpmc, 0x1f0));
	printf("pads:");
	for (unsigned off = 0x7a; off <= 0xd0; off += 2)
		printf(" %03x=%04x", off + 0x30, *(volatile uint16_t *)(pad + 0x30 + off));
	printf("\n");
}

static void uboot(void)
{
	static const uint32_t cfg[6] = {
		0x00001800, 0x00060600, 0x00060600, 0x04010401, 0x01040606, 0x1f0f0380,
	};
	wr32(gpmc, 0x78, 0);			/* CS0 off while reconfiguring */
	sleep_us(1000);
	for (int i = 0; i < 6; i++)
		wr32(gpmc, 0x60 + 4 * i, cfg[i]);
	/* base 0x30000000, 16 MiB mask (0xf), CSVALID */
	wr32(gpmc, 0x78, (0xf << 8) | (1 << 6) | (0x30000000u >> 24));
	sleep_us(1000);
}

static void cmd(uint16_t c)  { *(volatile uint16_t *)(gpmc + 0x7c) = c; }
static void addr(uint16_t a) { *(volatile uint16_t *)(gpmc + 0x80) = a; }
static uint16_t data(void)   { return *(volatile uint16_t *)(gpmc + 0x84); }

static void id(void)
{
	cmd(0xff);
	sleep_us(5000);
	cmd(0x70);
	printf("status after reset: 0x%04x (want bit 6 = ready)\n", data());
	cmd(0x90);
	addr(0x00);
	sleep_us(100);
	printf("ID:");
	for (int i = 0; i < 5; i++)
		printf(" %04x", data());
	printf("\n");
	cmd(0x70);
	printf("status: 0x%04x\n", data());
}

int main(int argc, char **argv)
{
	int fd = open("/dev/mem", O_RDWR | O_SYNC);
	if (fd < 0) { perror("/dev/mem"); return 1; }
	gpmc = map(fd, GPMC_BASE);
	pad = map(fd, PAD_BASE);

	if (argc >= 2 && !strcmp(argv[1], "dump")) {
		dump();
	} else if (argc >= 2 && !strcmp(argv[1], "uboot")) {
		uboot();
		dump();
	} else if (argc >= 2 && !strcmp(argv[1], "id")) {
		id();
	} else if (argc >= 2 && !strcmp(argv[1], "pads")) {
		/* core 0x2030..0x2264, 36xx core2 0x25a0..0x25fc, wkup 0x2a00..0x2a5c */
		static const unsigned r[3][2] = { {0x030, 0x264}, {0x5a0, 0x5fc}, {0xa00, 0xa5c} };
		for (int i = 0; i < 3; i++)
			for (unsigned off = r[i][0]; off < r[i][1]; off += 2)
				printf("0x%04x 0x%04x\n", 0x2000 + off,
				       *(volatile uint16_t *)(pad + off));
	} else if (argc == 4 && !strcmp(argv[1], "pad")) {
		unsigned off = strtoul(argv[2], NULL, 0);
		unsigned val = strtoul(argv[3], NULL, 0);
		if (off < 0x30 || off > 0xa5c || (off & 1)) {
			fprintf(stderr, "pad offset 0x30..0xa5c (from 0x48002000), even\n");
			return 1;
		}
		*(volatile uint16_t *)(pad + off) = val;
		printf("pad 0x%x = 0x%04x\n", PAD_BASE + off, *(volatile uint16_t *)(pad + off));
	} else {
		fprintf(stderr, "usage: gpmcprobe dump|uboot|id|pads|pad OFF VAL\n");
		return 1;
	}
	return 0;
}

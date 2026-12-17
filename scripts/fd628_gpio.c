// fd628_gpio: userspace bit-bang для 7-сегментного дисплея FD628/TM1628
// на X96 Max (Amlogic S905X2). Линии: DAT=gpio63, CLK=gpio64 (periphs-banks),
// STB=gpio10 (aobus-banks). Протокол TM1628: 3-wire, LSB-first.
//
// Использование:
//   fd628_gpio 3f 06 6d 7f          — показать 4 байта в регистры 0..3
//   fd628_gpio 3f 06 6d 7f 00       — то же + 5-й байт (иконки, регистр 4)
//   fd628_gpio --sweep              — перебор: все цифры = 1<<bit, биты 0..7
//   fd628_gpio --digits 1 2 3 4     — показать цифры по таблице seg_digit[]
//
// Значения — hex (0x.. или ..) либо decimal.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <time.h>
#include <linux/gpio.h>

#define CHIP_PERICHS "/dev/gpiochip0"
#define CHIP_AOBUS   "/dev/gpiochip1"
#define LINE_DAT 63
#define LINE_CLK 64
#define LINE_STB 10
#define DLY_NS 3000
static uint8_t g_mode = 0x00;   /* команда режима: 0x00..0x03 */
static int g_msb = 0;           /* 1 = MSB-first */
static int g_swap = 0;          /* 1 = поменять местами CLK/DAT */
static int g_compound = 0;      /* 1 = всё одним кадром (compound) */

static int fd_p = -1, fd_a = -1;
static struct gpiohandle_data v_p, v_a;

static void apply(int fd, struct gpiohandle_data *v)
{
	if (ioctl(fd, GPIOHANDLE_SET_LINE_VALUES_IOCTL, v) < 0)
		perror("GPIOHANDLE_SET_LINE_VALUES");
}
/* v_p.values[0] = DAT (63), v_p.values[1] = CLK (64) */
static void dat(int x) { v_p.values[g_swap ? 1 : 0] = x ? 1 : 0; apply(fd_p, &v_p); }
static void clk(int x) { v_p.values[g_swap ? 0 : 1] = x ? 1 : 0; apply(fd_p, &v_p); }
static void stb(int x) { v_a.values[0] = x ? 1 : 0; apply(fd_a, &v_a); }
static void dly(void)
{
	struct timespec a, b;
	clock_gettime(CLOCK_MONOTONIC, &a);
	for (;;) {
		clock_gettime(CLOCK_MONOTONIC, &b);
		long d = (b.tv_sec - a.tv_sec) * 1000000000L + (b.tv_nsec - a.tv_nsec);
		if (d >= DLY_NS)
			break;
	}
}

static void wbyte(uint8_t b)
{
	for (int i = 0; i < 8; i++) {
		if (g_msb) {
			dat((b >> (7 - i)) & 1);
		} else {
			dat(b & 1);
		}
		dly();
		clk(1); dly();
		clk(0); dly();
		if (!g_msb)
			b >>= 1;
	}
}

static void frame(const uint8_t *buf, int n)
{
	stb(0); dly();
	for (int i = 0; i < n; i++)
		wbyte(buf[i]);
	dly();
	stb(1); dly();
}

static int open_chip(const char *path, unsigned int line, struct gpiohandle_data *v, int idx)
{
	int fd = open(path, O_RDWR);
	if (fd < 0) { perror(path); return -1; }
	struct gpiohandle_request req;
	memset(&req, 0, sizeof(req));
	req.lineoffsets[0] = line;
	req.flags = GPIOHANDLE_REQUEST_OUTPUT;
	strncpy(req.consumer_label, "fd628_gpio", sizeof(req.consumer_label) - 1);
	if (idx == 0) {           /* два пина одним хендлом: DAT, CLK */
		req.lineoffsets[1] = LINE_CLK;
		req.lines = 2;
	}
	else {
		req.lines = 1;
	}
	if (ioctl(fd, GPIO_GET_LINEHANDLE_IOCTL, &req) < 0) { perror("GPIO_GET_LINEHANDLE"); close(fd); return -1; }
	memset(v, 0, sizeof(*v));
	apply(req.fd, v);
	if (idx == 1) {           /* STB: на простой — высокий уровень */
		v->values[0] = 1;
		apply(req.fd, v);
		dly();
	}
	close(fd);
	return req.fd;
}

static void show(const uint8_t *d, int n)
{
	if (g_compound) {
		uint8_t buf[24];
		int k = 0;
		buf[k++] = g_mode;      /* Cmd1: display mode */
		buf[k++] = 0x40;        /* Cmd2: write data, auto-increment */
		buf[k++] = 0xC0;        /* Cmd3: start address 0 */
		for (int i = 0; i < n && k < 20; i++)
			buf[k++] = d[i];
		buf[k++] = 0x88 | 7;    /* Cmd4: display on, brightness 7 (в том же кадре!) */
		frame(buf, k);
		return;
	}
	uint8_t mode = g_mode;
	frame(&mode, 1);
	uint8_t inc = 0x40;              /* auto-increment */
	frame(&inc, 1);
	uint8_t buf[16];
	buf[0] = 0xC0;                   /* write from address 0 */
	for (int i = 0; i < n; i++)
		buf[1 + i] = d[i];
	frame(buf, 1 + n);
	uint8_t br = 0x88 | 7;           /* display on, brightness 7 */
	frame(&br, 1);
}

static int parse(const char *s)
{
	char *end = NULL;
	long v = strtol(s, &end, 16);            /* сначала hex: "7f" */
	if (end && *end == '\0' && end != s)
		return (int)(v & 0xff);
	v = strtol(s, &end, 10);                 /* иначе decimal: "127" */
	if (end && *end == '\0' && end != s)
		return (int)(v & 0xff);
	fprintf(stderr, "bad value: %s\n", s);
	exit(2);
}

int main(int argc, char **argv)
{
	fd_p = open_chip(CHIP_PERICHS, LINE_DAT, &v_p, 0);
	fd_a = open_chip(CHIP_AOBUS, LINE_STB, &v_a, 1);
	if (fd_p < 0 || fd_a < 0) return 1;

	if (argc >= 2 && strcmp(argv[1], "--compound") == 0) {
		g_compound = 1; argv++; argc--;
	}
	if (argc >= 2 && strcmp(argv[1], "--swap") == 0) {
		g_swap = 1; argv++; argc--;
	}
	if (argc >= 2 && strcmp(argv[1], "--msb") == 0) {
		g_msb = 1;
		argv++; argc--;
	}
	if (argc >= 3 && strcmp(argv[1], "--mode") == 0) {
		g_mode = (uint8_t)(parse(argv[2]) & 0x03);
		printf("mode=0x%02X\n", g_mode); fflush(stdout);
		argv += 2; argc -= 2;
	}
	if (argc >= 2 && strcmp(argv[1], "--sweep") == 0) {
		for (int bit = 0; bit < 8; bit++) {
			uint8_t d[4];
			for (int i = 0; i < 4; i++) d[i] = 1 << bit;
			printf("bit %d\n", bit); fflush(stdout);
			show(d, 4);
			sleep(3);
		}
		return 0;
	}
	if (argc >= 2 && strcmp(argv[1], "--digits") == 0) {
		static const uint8_t tbl[10] = {0x3f,0x30,0x5b,0x79,0x74,0x6d,0x6f,0x38,0x7f,0x7d};
		uint8_t d[4];
		for (int i = 0; i < 4; i++) d[i] = tbl[(argc > 2 + i ? atoi(argv[2 + i]) : 0) % 10];
		show(d, 4);
		return 0;
	}
	if (argc < 2) {
		fprintf(stderr, "usage: %s d0 d1 d2 d3 [icons]\n       %s --sweep\n       %s --digits N N N N\n", argv[0], argv[0], argv[0]);
		return 2;
	}
	uint8_t d[8];
	int n = 0;
	for (int i = 1; i < argc && n < 8; i++)
		d[n++] = parse(argv[i]);
	show(d, n);
	return 0;
}

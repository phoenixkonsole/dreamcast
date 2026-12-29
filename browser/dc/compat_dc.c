/*
 * What KallistiOS does not have: access(), random numbers for TLS and a small
 * iconv().
 * (c) 2026 Pascal Papara, GPL v2.
 *
 * iconv knows UTF-8, UTF-16 and the western character sets. Pages in other
 * sets are refused by iconv_open(), as on any system without that converter.
 */
#include <errno.h>
#include <iconv.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

int access(const char *path, int mode)
{
	struct stat st;

	(void)mode;
	return stat(path, &st);
}

#ifdef __DREAMCAST__
#include <arch/timer.h>
#include <unistd.h>
#include <dc/cdrom.h>
#include <dc/syscalls.h>

/* fs_iso9660 waits for the last bytes of a file until this says 0. When they are
 * also the last ones of the sector, the whole command is over by then and the
 * answer can stay 1 for ever: files of 2048 n - 1 to 2048 n - 31 bytes. Linked
 * with --wrap (build.sh). */
int __real_syscall_gdrom_dma_check(gdc_cmd_hnd_t hnd, size_t *size);
int __wrap_syscall_gdrom_dma_check(gdc_cmd_hnd_t hnd, size_t *size);
int __wrap_syscall_gdrom_dma_check(gdc_cmd_hnd_t hnd, size_t *size)
{
	cd_cmd_chk_status_t status;
	int r = __real_syscall_gdrom_dma_check(hnd, size);

	if (r == 1) {
		const int c = syscall_gdrom_check_command(hnd, &status);
		if (c == CD_CMD_COMPLETED || c == CD_CMD_NOT_FOUND) {
			*size = 0;
			r = 0;
		}
	}
	return r;
}

/* The console has no source of noise. This mixes the state of the memory
 * (getentropy of KallistiOS) with the jitter of memory accesses against the
 * timer. mbedTLS hashes it. */
int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen)
{
	static volatile uint32_t *const uncached = (volatile uint32_t *)0xac000000;
	uint32_t mix = 0;

	(void)data;
	if (getentropy(output, len) < 0)
		return -1;
	for (size_t i = 0; i < len; i++) {
		for (int j = 0; j < 16; j++) {
			mix += uncached[(mix >> 8 & 0x3ffff) + 0x4000];
			mix = (mix << 7 | mix >> 25) ^ (uint32_t)timer_ns_gettime64();
		}
		output[i] ^= mix ^ mix >> 8 ^ mix >> 16 ^ mix >> 24;
	}
	*olen = len;
	return 0;
}
#endif

enum { UTF8, UTF16LE, UTF16BE, UTF16, ASCII, LATIN1, CP1252, LATIN9 };

static const struct { const char *name; int set; } names[] = {
	{ "UTF-8", UTF8 }, { "UTF8", UTF8 }, { "UTF-16LE", UTF16LE }, { "UTF-16BE", UTF16BE }, { "UTF-16", UTF16 },
	{ "US-ASCII", ASCII }, { "ASCII", ASCII }, { "ISO-8859-1", LATIN1 }, { "ISO8859-1", LATIN1 },
	{ "LATIN1", LATIN1 }, { "WINDOWS-1252", CP1252 }, { "CP1252", CP1252 }, { "ISO-8859-15", LATIN9 },
	{ "ISO8859-15", LATIN9 },
};

static const uint16_t cp1252[32] = {
	0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d,
	0x8f, 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d,
	0x17e, 0x178 };
static const uint16_t latin9[8][2] = { { 0xa4, 0x20ac }, { 0xa6, 0x160 }, { 0xa8, 0x161 }, { 0xb4, 0x17d },
	{ 0xb8, 0x17e }, { 0xbc, 0x152 }, { 0xbd, 0x153 }, { 0xbe, 0x178 } };

static int find(const char *name)
{
	size_t n = strcspn(name, "/");          /* without //TRANSLIT */

	for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (strlen(names[i].name) == n && strncasecmp(names[i].name, name, n) == 0)
			return names[i].set;
	return -1;
}

iconv_t iconv_open(const char *to, const char *from)
{
	int t = find(to), f = find(from);

	if (t < 0 || f < 0) {
		errno = EINVAL;
		return (iconv_t)-1;
	}
	return (iconv_t)(intptr_t)(0x100 | t << 4 | f);
}

int iconv_close(iconv_t cd)
{
	(void)cd;
	return 0;
}

/* bytes read; 0: incomplete, -1: invalid */
static int decode(int set, const uint8_t *s, size_t n, uint32_t *c)
{
	if (set == UTF8) {
		int len = s[0] < 0x80 ? 1 : s[0] < 0xc2 ? 0 : s[0] < 0xe0 ? 2 : s[0] < 0xf0 ? 3 : s[0] < 0xf5 ? 4 : 0;
		if (len == 0)
			return -1;
		*c = len == 1 ? s[0] : s[0] & (0x7f >> len);
		for (int i = 1; i < len; i++) {
			if ((size_t)i >= n)
				return 0;
			if ((s[i] & 0xc0) != 0x80)
				return -1;
			*c = *c << 6 | (s[i] & 0x3f);
		}
		if ((len == 3 && *c < 0x800) || (len == 4 && (*c < 0x10000 || *c > 0x10ffff)) ||
		    (*c >= 0xd800 && *c < 0xe000))
			return -1;
		return len;
	}
	if (set <= UTF16) {
		int hi = set == UTF16BE ? 0 : 1;
		uint32_t a, b;
		if (n < 2)
			return 0;
		a = s[hi] << 8 | s[1 - hi];
		*c = a;
		if (a < 0xd800 || a >= 0xe000)
			return 2;
		if (a >= 0xdc00)
			return -1;
		if (n < 4)
			return 0;
		b = s[2 + hi] << 8 | s[3 - hi];
		if (b < 0xdc00 || b >= 0xe000)
			return -1;
		*c = 0x10000 + ((a - 0xd800) << 10) + (b - 0xdc00);
		return 4;
	}
	*c = s[0];
	if (set == ASCII && *c > 0x7f)
		return -1;
	if (set == CP1252 && *c >= 0x80 && *c < 0xa0)
		*c = cp1252[*c - 0x80];
	if (set == LATIN9)
		for (int i = 0; i < 8; i++)
			if (latin9[i][0] == s[0])
				*c = latin9[i][1];
	return 1;
}

/* bytes for o, 0: not in this set */
static int encode(int set, uint32_t c, uint8_t *o)
{
	if (set == UTF8) {
		if (c < 0x80) {
			o[0] = c;
			return 1;
		}
		int len = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
		for (int i = len - 1; i > 0; i--, c >>= 6)
			o[i] = 0x80 | (c & 0x3f);
		o[0] = (0xf00 >> len) | c;
		return len;
	}
	if (set <= UTF16) {
		int hi = set == UTF16BE ? 0 : 1, len = 2;
		if (c >= 0x10000) {
			uint32_t low = 0xdc00 + ((c - 0x10000) & 0x3ff);
			o[2 + hi] = low >> 8;
			o[3 - hi] = low;
			c = 0xd800 + ((c - 0x10000) >> 10);
			len = 4;
		}
		o[hi] = c >> 8;
		o[1 - hi] = c;
		return len;
	}
	if (set == CP1252)
		for (int i = 0; i < 32; i++)
			if (cp1252[i] == c) {
				o[0] = 0x80 + i;
				return 1;
			}
	if (set == LATIN9)
		for (int i = 0; i < 8; i++) {
			if (latin9[i][1] == c) {
				o[0] = latin9[i][0];
				return 1;
			}
			if (latin9[i][0] == c)
				return 0;
		}
	if (c >= (set == ASCII ? 0x80 : 0x100) || (set == CP1252 && c >= 0x80 && c < 0xa0))
		return 0;
	o[0] = c;
	return 1;
}

size_t iconv(iconv_t cd, char **restrict in, size_t *restrict in_left, char **restrict out, size_t *restrict out_left)
{
	int from = (intptr_t)cd & 15, to = (intptr_t)cd >> 4 & 15;

	if (in == NULL || *in == NULL)
		return 0;
	while (*in_left > 0) {
		uint32_t c;
		uint8_t o[4];
		int r = decode(from, (const uint8_t *)*in, *in_left, &c), w;
		if (r <= 0) {
			errno = r < 0 ? EILSEQ : EINVAL;
			return (size_t)-1;
		}
		w = encode(to, c, o);
		if (w == 0) {
			errno = EILSEQ;
			return (size_t)-1;
		}
		if ((size_t)w > *out_left) {
			errno = E2BIG;
			return (size_t)-1;
		}
		memcpy(*out, o, w);
		*out += w;
		*out_left -= w;
		*in += r;
		*in_left -= r;
	}
	return 0;
}

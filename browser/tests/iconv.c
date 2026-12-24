/* cc browser/tests/iconv.c -o /tmp/t && /tmp/t : the small iconv against that of the system */
#include <assert.h>
#include <iconv.h>
static iconv_t (*sys_open)(const char *, const char *) = iconv_open;
static size_t (*sys_conv)(iconv_t, char **, size_t *, char **, size_t *) = iconv;
#define iconv_open my_open
#define iconv_close my_close
#define iconv my_iconv
#define access my_access
#include "../dc/compat_dc.c"

int main(void)
{
	static const char *sets[] = { "UTF-8", "UTF-16LE", "UTF-16BE", "ASCII", "ISO-8859-1", "ISO-8859-15", "CP1252" };
	unsigned rnd = 1, same = 0;
	for (int n = 0; n < 2000000; n++) {
		const char *f = sets[(rnd >> 8) % 7], *t = sets[(rnd >> 12) % 7];
		char in[8], a[40], b[40], *ip = in, *jp = in, *ap = a, *bp = b;
		size_t len, il, jl, al, bl, r, s;
		static iconv_t cache[7][7];
		iconv_t *sys = &cache[(rnd >> 8) % 7][(rnd >> 12) % 7];
		for (int i = 0; i < 8; i++) {
			rnd = rnd * 1103515245 + 12345;
			in[i] = rnd >> 16;
			if (f == sets[0] && i && (rnd & 0x7000000))
				in[i] = 0x80 | (in[i] & 0x3f);
			if (f == sets[0] && (uint8_t)in[i] > 0xf3)	/* glibc takes more than Unicode has */
				in[i] = 'x';
		}
		len = 1 + (rnd >> 20) % 8;
		il = jl = len;
		al = bl = (rnd >> 24) % 40;
		if (!*sys) *sys = sys_open(t, f);
		sys_conv(*sys, 0, 0, 0, 0);
		r = my_iconv(my_open(t, f), &ip, &il, &ap, &al);
		s = sys_conv(*sys, &jp, &jl, &bp, &bl);
		/* glibc does not have the five empty places of CP1252 */
		if (memchr(in, 0x81, 8) || memchr(in, 0x8d, 8) || memchr(in, 0x8f, 8) || memchr(in, 0x90, 8) || memchr(in, 0x9d, 8))
			continue;
		if (r != s || ip != jp || ap - a != bp - b || memcmp(a, b, ap - a)) {
			printf("%s -> %s: %zd/%zd read %td/%td wrote %td/%td\n", f, t, (ssize_t)r, (ssize_t)s, ip - in,
			       jp - in, ap - a, bp - b);
			for (size_t i = 0; i < len; i++) printf("%02x ", (uint8_t)in[i]);
			printf("\n");
			return 1;
		}
		same++;
	}
	printf("%u conversions as in the system\n", same);
	return 0;
}

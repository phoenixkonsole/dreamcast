/* The sums of the GTE with the multiply and accumulate unit of the SH-4: mac.w takes two 16 bit values and adds their product to
 * 64 bits, which are the three steps of every row of a matrix. The flags of an overflow of the 44 bits come from the whole sum,
 * not from every step. */
#ifndef __GTE_SH4_H__
#define __GTE_SH4_H__

/* tr * 4096 + m[0] * v[0] + m[1] * v[1] + m[2] * v[2] */
static inline force_inline s32 sh4_row(u32 id, u32 *flags, s32 tr, const s16 *m, const s16 *v, int shift)
{
	s32 hi, lo;

	asm("lds %[h], mach\n\tlds %[l], macl\n\t"
	    "mac.w @%[m]+, @%[v]+\n\tmac.w @%[m]+, @%[v]+\n\tmac.w @%[m]+, @%[v]+\n\t"
	    "sts mach, %[hi]\n\tsts macl, %[lo]"
	    : [hi]"=&r"(hi), [lo]"=&r"(lo), [m]"+&r"(m), [v]"+&r"(v)
	    : [h]"r"(tr >> 20), [l]"r"(tr << 12), "m"(*(const s16 (*)[3])m), "m"(*(const s16 (*)[3])v)
	    : "mach", "macl");
#ifndef FLAGLESS
	if (unlikely((u32)(hi + 2048) >> 12))
		*flags |= 1u << (hi < 0 ? 28 - id : 31 - id);
#endif
	return shift ? (s32)((hi << 20) | ((u32)lo >> 12)) : lo;
}

/* a * b + c, and the flags of MAC0; the upper 16 bits */
static inline force_inline s32 sh4_screen(u32 *flags, s32 a, s32 b, s32 c)
{
	s64 r = (s64)a * b + c;
#ifndef FLAGLESS
	if (unlikely((s32)(r >> 32) != (s32)r >> 31))
		*flags |= 1u << (16 + (s32)(r >> 63));
#endif
	return (s32)(r >> 16);
}

extern const u8 gte_divider_tab[], gte_clz_tab[256];

static inline force_inline u32 sh4_divide(u32 n, u32 d)
{
	int shift = d & 0xff00 ? gte_clz_tab[d >> 8] : 8 + gte_clz_tab[d];
	int nd = d << shift;
	int seed = gte_divider_tab[(nd - 0x8000 + 0x40) >> 7] + 0x101;
	int err = ((0x80 - seed * nd) >> 8) & 0x1ffff;
	u32 reciprocal = (seed * err + 0x80) >> 8;

	return ((u64)reciprocal * (n << shift) + 0x8000) >> 16;
}

int sh4_persp(const s16 *v, const u32 *cp2c, s32 *out, int n);

#endif

/* The rest of the system of the PSP: picture, buttons, clock, power, dialogues, small functions. And how a call finds its function: programs
 * name them by the first four bytes of the SHA-1 of the name, so the names are all that is needed here.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <time.h>
#include "psp.h"

const char *str(u32 a) { return good(a) ? AT(a) : ""; }
int save_file(const char *dir, const char *name, int write, u32 at, u32 *n, u32 most); int save_any(const char *dir);
char dialog_text[520];                              /* the platform shows it */

/* ---- picture */
static u32 fb_addr, fb_width, fb_format, disp_mode, disp_w = 480, disp_h = 272;
static void h_sceDisplaySetMode(void) { disp_mode = A0; disp_w = A1; disp_h = A2; RET(0); }
static void h_sceDisplayGetMode(void) { if (A0) M32(A0) = disp_mode; if (A1) M32(A1) = disp_w; if (A2) M32(A2) = disp_h; RET(0); }
static void h_sceDisplaySetFrameBuf(void) { fb_addr = A0; fb_width = A1; fb_format = A2; ge_display(A0, A1, A2); RET(0); }
static void h_sceDisplayGetFrameBuf(void) { if (A0) M32(A0) = fb_addr; if (A1) M32(A1) = fb_width; if (A2) M32(A2) = fb_format; RET(0); }
static void h_sceDisplayWaitVblank(void) { wait_vblank(1, 0); }
static void h_sceDisplayWaitVblankCB(void) { wait_vblank(1, 1); }
static void h_sceDisplayWaitVblankStart(void) { wait_vblank(1, 0); }
static void h_sceDisplayWaitVblankStartCB(void) { wait_vblank(1, 1); }
static void h_sceDisplayWaitVblankStartMulti(void) { wait_vblank(A0, 0); }
static void h_sceDisplayWaitVblankStartMultiCB(void) { wait_vblank(A0, 1); }
static void h_sceDisplayGetVcount(void) { RET(vcount); }
static void h_sceDisplayIsVblank(void) { RET(now_us() - vblank_us < 731); }
static void h_sceDisplayIsForeground(void) { RET(1); }
static u32 hcount(void) { u32 n = (u32)(now_us() - vblank_us) * 286 / PICTURE_US; return n > 285 ? 285 : n; }
static void h_sceDisplayGetCurrentHcount(void) { RET(hcount()); }
static void h_sceDisplayGetAccumulatedHcount(void) { RET(vcount * 286 + hcount()); }
static void h_sceDisplayGetFramePerSec(void) { cpu.f[0] = 59.9400599f; }
static void h_sceDisplaySetHoldMode(void) { RET(0); }
static void h_sceDisplayGetBrightness(void) { if (A0) M32(A0) = 84; if (A1) M32(A1) = 0; RET(0); }

/* ---- buttons */
static u32 pad_seen, pad_old, latch[4]; static int analog;
void pad_latch(void) { u32 b = pad.buttons; latch[0] |= b & ~pad_old; latch[1] |= pad_old & ~b; latch[2] |= b; latch[3] |= ~b; pad_old = b; }
static void pads(u32 at, int n, int neg) { for (int i = 0; i < n; i++, at += 16) { M32(at) = now_us(); M32(at + 4) = neg ? ~pad.buttons : pad.buttons; M8(at + 8) = analog ? pad.x : 128; M8(at + 9) = analog ? pad.y : 128; memset(AT(at + 10), 0, 6); } }
static void pad_read(int neg) { int n = A1; pads(A0, n > 64 ? 1 : n, neg); if (pad_seen == vcount) wait_vblank(1, 0); pad_seen = vcount + (pad_seen == vcount); RET(1); }
static void h_sceCtrlReadBufferPositive(void) { pad_read(0); }
static void h_sceCtrlReadBufferNegative(void) { pad_read(1); }
static void h_sceCtrlPeekBufferPositive(void) { pads(A0, A1 > 64 ? 1 : A1, 0); RET(1); }
static void h_sceCtrlPeekBufferNegative(void) { pads(A0, A1 > 64 ? 1 : A1, 1); RET(1); }
static void h_sceCtrlSetSamplingCycle(void) { RET(0); }
static void h_sceCtrlGetSamplingCycle(void) { M32(A0) = 0; RET(0); }
static void h_sceCtrlSetSamplingMode(void) { int w = analog; analog = A0; RET(w); }
static void h_sceCtrlGetSamplingMode(void) { M32(A0) = analog; RET(0); }
static void h_sceCtrlReadLatch(void) { memcpy(AT(A0), latch, 16); memset(latch, 0, 16); RET(1); }
static void h_sceCtrlPeekLatch(void) { memcpy(AT(A0), latch, 16); RET(1); }
static void h_sceCtrlSetIdleCancelThreshold(void) { RET(0); }
static void h_sceCtrlGetIdleCancelThreshold(void) { if (A0) M32(A0) = -1; if (A1) M32(A1) = -1; RET(0); }

/* ---- clock. Ticks are microseconds since the year 1 */
#define TICKS_1970 62135596800000000ull
static u32 date0; static u64 date_us;
static u64 tick(void) { if (!date0) { plat_date(&date0); date_us = now_us(); } return TICKS_1970 + date0 * 1000000ull + now_us() - date_us; }
static s64 days(int y, int m, int d) { y -= m <= 2; s64 e = (y >= 0 ? y : y - 399) / 400; u32 o = y - e * 400, a = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; return e * 146097 + (o * 365 + o / 4 - o / 100 + a) - 306; }
static void to_date(u64 t, u32 at) {
	u32 us = t % 1000000; u64 s = t / 1000000; u32 r = s % 86400; s64 z = (s64)(s / 86400) + 306; s64 e = z / 146097; u32 o = z - e * 146097, yo = (o - o / 1460 + o / 36524 - o / 146096) / 365, dy = o - (365 * yo + yo / 4 - yo / 100), mp = (5 * dy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9;
	u16 *p = AT(at); p[0] = yo + e * 400 + (m <= 2); p[1] = m; p[2] = dy - (153 * mp + 2) / 5 + 1; p[3] = r / 3600; p[4] = r / 60 % 60; p[5] = r % 60; M32(at + 12) = us;
}
static u64 from_date(u32 at) { u16 *p = AT(at); return (u64)(days(p[0], p[1], p[2])) * 86400000000ull + (p[3] * 3600 + p[4] * 60 + p[5]) * 1000000ull + M32(at + 12); }
static u64 get64(u32 a) { return M32(a) | (u64)M32(a + 4) << 32; } static void put64(u32 a, u64 v) { M32(a) = v; M32(a + 4) = v >> 32; }
static void h_sceRtcGetCurrentTick(void) { put64(A0, tick()); RET(0); }
static void h_sceRtcGetTickResolution(void) { RET(1000000); }
static void h_sceRtcGetCurrentClock(void) { to_date(tick() + (s32)A1 * 60000000ll, A0); RET(0); }
static void h_sceRtcGetCurrentClockLocalTime(void) { to_date(tick(), A0); RET(0); }
static void h_sceRtcSetTick(void) { to_date(get64(A1), A0); RET(0); }
static void h_sceRtcGetTick(void) { put64(A1, from_date(A0)); RET(0); }
static void h_sceRtcConvertUtcToLocalTime(void) { put64(A1, get64(A0)); RET(0); }
static void h_sceRtcConvertLocalTimeToUTC(void) { put64(A1, get64(A0)); RET(0); }
static void h_sceRtcGetDayOfWeek(void) { RET((days(A0, A1, A2) + 1) % 7); }
static int leap(int y) { return (y % 4 == 0 && y % 100) || y % 400 == 0; }
static void h_sceRtcIsLeapYear(void) { RET(leap(A0)); }
static void h_sceRtcGetDaysInMonth(void) { static const u8 d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; RET(d[(A1 - 1) % 12] + (A1 == 2 && leap(A0))); }
static void h_sceRtcCheckValid(void) { RET(0); }
static void h_sceRtcCompareTick(void) { u64 a = get64(A0), b = get64(A1); RET(a < b ? -1 : a > b); }
static void rtc_add(u64 unit) { put64(A0, get64(A1) + (s64)(A2 | (u64)A3 << 32) * unit); RET(0); }
static void rtc_add32(u64 unit) { put64(A0, get64(A1) + (s64)(s32)A2 * unit); RET(0); }
static void h_sceRtcTickAddTicks(void) { rtc_add(1); }
static void h_sceRtcTickAddMicroseconds(void) { rtc_add(1); }
static void h_sceRtcTickAddSeconds(void) { rtc_add(1000000); }
static void h_sceRtcTickAddMinutes(void) { rtc_add(60000000); }
static void h_sceRtcTickAddHours(void) { rtc_add32(3600000000ull); }
static void h_sceRtcTickAddDays(void) { rtc_add32(86400000000ull); }
static void h_sceRtcTickAddWeeks(void) { rtc_add32(604800000000ull); }
static void h_sceRtcSetTime_t(void) { to_date(TICKS_1970 + (u64)A1 * 1000000, A0); RET(0); }
static void h_sceRtcGetTime_t(void) { M32(A1) = (from_date(A0) - TICKS_1970) / 1000000; RET(0); }
static void h_sceRtcGetAccumulativeTime(void) { RET64(now_us()); }
static void h_sceKernelLibcTime(void) { u32 t = (tick() - TICKS_1970) / 1000000; if (A0) M32(A0) = t; RET(t); }
static void h_sceKernelLibcClock(void) { RET((u32)now_us()); }
static void h_sceKernelLibcGettimeofday(void) { u64 t = tick() - TICKS_1970; if (A0) { M32(A0) = t / 1000000; M32(A0 + 4) = t % 1000000; } if (A1) put64(A1, 0); RET(0); }

/* ---- small functions */
static u32 mt(u32 at, int seed, u32 s) {            /* the generator MT19937: index, then 624 words */
	u32 *x = AT(at + 4), *i = AT(at); if (seed) { x[0] = s; for (int k = 1; k < 624; k++) x[k] = 1812433253u * (x[k - 1] ^ x[k - 1] >> 30) + k; *i = 0; return 0; }
	u32 k = *i % 624, n = (k + 1) % 624, y = (x[k] & 0x80000000) | (x[n] & 0x7FFFFFFF); x[k] = x[(k + 397) % 624] ^ y >> 1 ^ (y & 1 ? 0x9908B0DF : 0); y = x[k]; *i = n; y ^= y >> 11; y ^= y << 7 & 0x9D2C5680; y ^= y << 15 & 0xEFC60000; return y ^ y >> 18;
}
static void h_sceKernelUtilsMt19937Init(void) { mt(A0, 1, A1); RET(0); }
static void h_sceKernelUtilsMt19937UInt(void) { RET(mt(A0, 0, 0)); }
static void h_sceKernelDcacheWritebackAll(void) { ge_written(0, ~0u); RET(0); }
static void h_sceKernelDcacheWritebackInvalidateAll(void) { ge_written(0, ~0u); RET(0); }
static void h_sceKernelDcacheWritebackRange(void) { ge_written(A0, A1); RET(0); }
static void h_sceKernelDcacheWritebackInvalidateRange(void) { ge_written(A0, A1); RET(0); }
static void h_sceKernelDcacheInvalidateRange(void) { RET(0); }
static void h_sceKernelIcacheInvalidateAll(void) { cpu_forget(0, ~0u); RET(0); }
static void h_sceKernelIcacheInvalidateRange(void) { cpu_forget(A0 & 0x3FFFFFFF, (A0 & 0x3FFFFFFF) + A1); RET(0); }
static void h_sceKernelIcacheClearAll(void) { cpu_forget(0, ~0u); RET(0); }
static void h_sceKernelMemset(void) { memset(AT(A0), A1, A2); RET(A0); }
static void h_sceKernelMemcpy(void) { memcpy(AT(A0), AT(A1), A2); RET(A0); }
static u32 rol(u32 x, int n) { return x << n | x >> (32 - n); }
static void sha1(const u8 *p, u32 n, u32 *h) {
	static const u32 first[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 }; memcpy(h, first, 20); u32 done = 0, all = (n + 9 + 63) & ~63u;
	for (; done < all; done += 64) {
		u32 w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
		for (int i = 0; i < 16; i++) { w[i] = 0; for (int k = 0; k < 4; k++) { u32 at = done + i * 4 + k; w[i] = w[i] << 8 | (at < n ? p[at] : at == n ? 0x80 : 0); } } if (done + 64 == all) { w[14] = n >> 29; w[15] = n << 3; }
		for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
		for (int i = 0; i < 80; i++) { u32 f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1 : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6, t = rol(a, 5) + f + e + w[i]; e = d; d = c; c = rol(b, 30); b = a; a = t; }
		h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
	}
}
static void h_sceKernelUtilsSha1Digest(void) { u32 h[5]; sha1(AT(A0), A1, h); for (int i = 0; i < 5; i++) h[i] = __builtin_bswap32(h[i]); memcpy(AT(A2), h, 20); RET(0); }

/* ---- modules. Those of the system are all there already */
static u32 fake = 0x40001;
static void h_sceKernelLoadModule(void) { say("module %s", str(A0)); RET(fake++); }
static void h_sceKernelLoadModuleByID(void) { RET(fake++); }
static void h_sceKernelStartModule(void) { if (A3) M32(A3) = 0; RET(A0); }
static void h_sceKernelStopModule(void) { RET(0); }
static void h_sceKernelUnloadModule(void) { RET(0); }
static void h_sceKernelSelfStopUnloadModule(void) { exit_game = 1; cpu.left = 0; RET(0); }
static void h_sceKernelStopUnloadSelfModule(void) { exit_game = 1; cpu.left = 0; RET(0); }
static void h_sceKernelGetModuleId(void) { RET(module.uid); }
static void h_sceKernelGetModuleIdByAddress(void) { RET(module.uid); }
static void h_sceKernelGetModuleIdList(void) { if (A0 && A1 >= 4) M32(A0) = module.uid; if (A2) M32(A2) = 1; RET(0); }
#define NO_ATRAC(n) static void h_##n(void) { RET(0x80630006); }        /* a kind that is not known */
NO_ATRAC(sceAtracGetAtracID) NO_ATRAC(sceAtracSetDataAndGetID) NO_ATRAC(sceAtracSetHalfwayBufferAndGetID) NO_ATRAC(sceAtracSetData) NO_ATRAC(sceAtracSetHalfwayBuffer) NO_ATRAC(sceAtracDecodeData)
/* Some look for the functions of a module of the system in its description instead of asking for them by their numbers. There is one for
 * ATRAC3plus: nothing plays that here, but then the functions can say so */
static void h_sceKernelFindModuleByName(void) {
	static const u32 nid[] = { 0x780F88D1, 0x7A20E7AF, 0x0E2A73AB, 0x0FAE370E, 0x3F6E26B5, 0x6A8C3CD5, 0x9AE849A7, 0x5D268707, 0x7DB31251, 0x83E85EA0, 0x83BF7AFD, 0x61EB33F5, 0x868120B5, 0xD6A5F2F7, 0x36FAABFB, 0xA2BBA8BE, 0xE88F759B };
	enum { N = sizeof nid / 4, SIZE = 128 + N * 16 }; static u32 at; const char *n = str(A0); if (strcmp(n, "sceATRAC3plus_Library")) RET(0);
	if (!at || strcmp(AT(at + 8), n)) {
		if (!(at = mem_alloc("atrac", 1, SIZE, 0, NULL))) RET(0); memset(AT(at), 0, SIZE); u32 lib = at + 80, t = at + 128, f = t + N * 8;
		strcpy(AT(at + 8), n); M32(at + 64) = lib; M32(at + 68) = 16; strcpy(AT(lib + 16), "sceAtrac3plus"); M32(lib) = lib + 16; M8(lib + 8) = 4; M16(lib + 10) = N; M32(lib + 12) = t;
		for (int i = 0; i < N; i++) { M32(t + i * 4) = nid[i]; M32(t + (N + i) * 4) = f + i * 8; M32(f + i * 8) = 0x03E00008; M32(f + i * 8 + 4) = OP_SYSCALL(hle_find(nid[i], "sceAtrac3plus")); }
		cpu_forget(f, f + N * 8);
	}
	RET(at);
}
static void h_sceKernelQueryModuleInfo(void) { RET(0x8002012E); }
static void h_sceKernelDevkitVersion(void) { RET(0x06060010); }
static void h_sceKernelSetCompiledSdkVersion(void) { RET(0); }
static void h_sceKernelSetCompilerVersion(void) { RET(0); }
static void h_sceKernelGetCompiledSdkVersion(void) { RET(0x06060010); }
static void h_sceKernelRegisterDefaultExceptionHandler(void) { RET(0); }
static void h_sceKernelPrintf(void) { say("printf %s", str(A0)); RET(0); }
static void h_sceKernelRegisterKprintfHandler(void) { RET(0); }
static void h_sceKernelVolatileMemLock(void) { if (A1) M32(A1) = 0; if (A2) M32(A2) = 0; RET(0x80000021); }
static void h_sceKernelVolatileMemUnlock(void) { RET(0); }
static void h_sceKernelPowerTick(void) { RET(0); }
static void h_sceKernelPowerLock(void) { RET(0); }
static void h_sceKernelPowerUnlock(void) { RET(0); }

/* ---- power */
static int clock_cpu = 222, clock_bus = 111;
static void h_scePowerSetClockFrequency(void) { clock_cpu = A1; clock_bus = A2; RET(0); }
static void h_scePowerSetCpuClockFrequency(void) { clock_cpu = A0; RET(0); }
static void h_scePowerSetBusClockFrequency(void) { clock_bus = A0; RET(0); }
static void h_scePowerGetCpuClockFrequency(void) { RET(clock_cpu); }
static void h_scePowerGetCpuClockFrequencyInt(void) { RET(clock_cpu); }
static void h_scePowerGetCpuClockFrequencyFloat(void) { cpu.f[0] = clock_cpu; }
static void h_scePowerGetBusClockFrequency(void) { RET(clock_bus); }
static void h_scePowerGetBusClockFrequencyInt(void) { RET(clock_bus); }
static void h_scePowerGetBusClockFrequencyFloat(void) { cpu.f[0] = clock_bus; }
static void h_scePowerGetPllClockFrequencyInt(void) { RET(clock_cpu); }
static void h_scePowerGetPllClockFrequencyFloat(void) { cpu.f[0] = clock_cpu; }
static void h_scePowerRegisterCallback(void) { callback_notify(A1, 0x1000 | 0x80 | 100); RET(0); }
static void h_scePowerUnregisterCallback(void) { RET(0); }
static void h_scePowerIsPowerOnline(void) { RET(1); }
static void h_scePowerIsBatteryExist(void) { RET(1); }
static void h_scePowerIsBatteryCharging(void) { RET(0); }
static void h_scePowerIsLowBattery(void) { RET(0); }
static void h_scePowerGetBatteryLifePercent(void) { RET(100); }
static void h_scePowerGetBatteryLifeTime(void) { RET(600); }
static void h_scePowerGetBatteryTemp(void) { RET(28); }
static void h_scePowerGetBatteryVolt(void) { RET(4135); }
static void h_scePowerGetBatteryChargingStatus(void) { RET(0); }
static void h_scePowerTick(void) { RET(0); }
static void h_scePowerLock(void) { RET(0); }
static void h_scePowerUnlock(void) { RET(0); }

/* ---- dialogues of the system: 1 begins, 2 is there, 3 done, 4 goes, 0 nothing */
static int dlg, dlg_kind; static u32 dlg_at, dlg_old;
enum { D_SAVE = 1, D_MESSAGE, D_KEYS, D_NET };
static void dlg_start(int kind) { dlg_kind = kind; dlg = 1; dlg_at = A0; dlg_old = pad.buttons; RET(0); }
static int dlg_status(int kind) { if (dlg_kind != kind) return 0; int s = dlg; if (dlg == 1) dlg = 2; if (dlg == 4) { dlg = 0; dlg_kind = 0; } return s; }
static void dlg_result(u32 r) { M32(dlg_at + 28) = r; dlg = 3; dialog_text[0] = 0; }
static void saves(void) {
	u32 a = dlg_at, mode = M32(a + 0x30), n = M32(a + 0x7C); char dir[40], name[16]; snprintf(dir, sizeof dir, "%.13s%.20s", str(a + 0x3C), str(a + 0x4C)); snprintf(name, sizeof name, "%.13s", str(a + 0x64)); if (!*name) strcpy(name, "DATA.BIN");
	u32 list = M32(a + 0x60); if (list && good(list) && (mode == 4 || mode == 5 || mode == 6) ) for (int i = 0; i < 64 && M8(list + i * 20); i++) { char d[40]; snprintf(d, sizeof d, "%.13s%.20s", str(a + 0x3C), str(list + i * 20)); if (mode == 5 || save_any(d)) { strcpy(dir, d); snprintf(AT(a + 0x4C), 20, "%s", str(list + i * 20)); break; } }
	switch (mode) {
	case 1: case 3: case 5: dlg_result(save_file(dir, name, 1, M32(a + 0x74), &n, 0) ? 0x80110385 : 0); return;
	case 0: case 2: case 4: if (save_file(dir, name, 0, M32(a + 0x74), &n, M32(a + 0x78))) dlg_result(mode ? 0x80110307 : 0x80110307); else { M32(a + 0x7C) = n; dlg_result(0); } return;
	case 8: dlg_result(save_any(dir) ? 0 : 0x801103C7); return;
	}
	dlg_result(0x80110307);
}
static void h_sceUtilitySavedataInitStart(void) { dlg_start(D_SAVE); }
static void h_sceUtilitySavedataGetStatus(void) { RET(dlg_status(D_SAVE)); }
static void h_sceUtilitySavedataUpdate(void) { if (dlg == 2) saves(); RET(0); }
static void h_sceUtilitySavedataShutdownStart(void) { dlg = 4; RET(0); }
static void h_sceUtilityMsgDialogInitStart(void) { dlg_start(D_MESSAGE); if (M32(A0 + 0x34)) snprintf(dialog_text, 512, "%s", str(A0 + 0x3C)); else snprintf(dialog_text, 64, "Error %08X", (unsigned)M32(A0 + 0x38)); say("message: %s", dialog_text); RET(0); }
static void h_sceUtilityMsgDialogGetStatus(void) { RET(dlg_status(D_MESSAGE)); }
static void h_sceUtilityMsgDialogUpdate(void) { u32 b = pad.buttons & ~dlg_old; dlg_old = pad.buttons; if (dlg == 2 && b & 0x6000) { M32(dlg_at + 0x240) = b & 0x4000 ? 1 : 2; dlg_result(0); } RET(0); }
static void h_sceUtilityMsgDialogShutdownStart(void) { dlg = 4; dialog_text[0] = 0; RET(0); }
static void h_sceUtilityMsgDialogAbort(void) { dlg_result(1); RET(0); }
static void h_sceUtilityOskInitStart(void) { dlg_start(D_KEYS); }
static void h_sceUtilityOskGetStatus(void) { RET(dlg_status(D_KEYS)); }
static void h_sceUtilityOskUpdate(void) { if (dlg == 2) dlg_result(1); RET(0); }
static void h_sceUtilityOskShutdownStart(void) { dlg = 4; RET(0); }
static void h_sceUtilityNetconfInitStart(void) { dlg_start(D_NET); }
static void h_sceUtilityNetconfGetStatus(void) { RET(dlg_status(D_NET)); }
static void h_sceUtilityNetconfUpdate(void) { if (dlg == 2) dlg_result(1); RET(0); }
static void h_sceUtilityNetconfShutdownStart(void) { dlg = 4; RET(0); }
static void h_sceUtilityGetSystemParamInt(void) { int v = 0; switch (A0) { case 2: v = 0; break; case 8: v = plat_language(); break; case 9: v = 1; break; case 7: v = 0; break; } M32(A1) = v; RET(0); }
static void h_sceUtilityGetSystemParamString(void) { snprintf(AT(A1), A2, "Dreamcast"); RET(0); }
static void h_sceUtilitySetSystemParamInt(void) { RET(0); }
static void h_sceUtilityLoadModule(void) { RET(0); }
static void h_sceUtilityUnloadModule(void) { RET(0); }
static void h_sceUtilityLoadAvModule(void) { RET(0); }
static void h_sceUtilityUnloadAvModule(void) { RET(0); }
static void h_sceUtilityLoadNetModule(void) { RET(0); }
static void h_sceUtilityUnloadNetModule(void) { RET(0); }

/* ---- disc drive, network, others */
static void h_sceUmdCheckMedium(void) { RET(1); }
static void h_sceUmdActivate(void) { RET(0); }
static void h_sceUmdDeactivate(void) { RET(0); }
static void h_sceUmdGetDriveStat(void) { RET(0x32); }
static void h_sceUmdWaitDriveStat(void) { RET(0); }
static void h_sceUmdWaitDriveStatCB(void) { RET(0); }
static void h_sceUmdWaitDriveStatWithTimer(void) { RET(0); }
static void h_sceUmdGetErrorStat(void) { RET(0); }
static void h_sceUmdRegisterUMDCallBack(void) { callback_notify(A0, 0x32); RET(0); }
static void h_sceUmdUnRegisterUMDCallBack(void) { RET(0); }
static void h_sceUmdReplaceProhibit(void) { RET(0); }
static void h_sceUmdReplacePermit(void) { RET(0); }
static void h_sceWlanGetSwitchState(void) { RET(0); }
static void h_sceWlanDevIsPowerOn(void) { RET(0); }
static void h_sceWlanGetEtherAddr(void) { memset(AT(A0), 2, 6); RET(0); }
#define NO_NET 0x80410001
static void h_sceNetInit(void) { RET(NO_NET); }
static void h_sceNetApctlInit(void) { RET(NO_NET); }
static void h_sceNetInetInit(void) { RET(NO_NET); }
static void h_sceNetApctlConnect(void) { RET(NO_NET); }
static void h_sceNetApctlGetState(void) { M32(A0) = 0; RET(0); }
static void h_sceNetInetSocket(void) { RET(-1); }
static void h_sceImposeGetBatteryIconStatus(void) { if (A0) M32(A0) = 0; if (A1) M32(A1) = 3; RET(0); }
static void h_sceHprmIsHeadphoneExist(void) { RET(0); }
static void h_sceHprmIsRemoteExist(void) { RET(0); }
static void h_sceHprmPeekCurrentKey(void) { M32(A0) = 0; RET(0); }
static void h_sceOpenPSIDGetOpenPSID(void) { memset(AT(A0), 1, 16); RET(0); }

const Call misc_calls[] = {
	CALL(sceAtracGetAtracID), CALL(sceAtracSetDataAndGetID), CALL(sceAtracSetHalfwayBufferAndGetID), CALL(sceAtracSetData), CALL(sceAtracSetHalfwayBuffer), CALL(sceAtracDecodeData),
	CALL(sceDisplaySetMode), CALL(sceDisplayGetMode), CALL(sceDisplaySetFrameBuf), CALL(sceDisplayGetFrameBuf), CALL(sceDisplayWaitVblank), CALL(sceDisplayWaitVblankCB), CALL(sceDisplayWaitVblankStart), CALL(sceDisplayWaitVblankStartCB), CALL(sceDisplayWaitVblankStartMulti), CALL(sceDisplayWaitVblankStartMultiCB), CALL(sceDisplayGetVcount), CALL(sceDisplayIsVblank), CALL(sceDisplayIsForeground), CALL(sceDisplayGetCurrentHcount), CALL(sceDisplayGetAccumulatedHcount), CALL(sceDisplayGetFramePerSec), CALL(sceDisplaySetHoldMode), CALL(sceDisplayGetBrightness),
	CALL(sceCtrlReadBufferPositive), CALL(sceCtrlReadBufferNegative), CALL(sceCtrlPeekBufferPositive), CALL(sceCtrlPeekBufferNegative), CALL(sceCtrlSetSamplingCycle), CALL(sceCtrlGetSamplingCycle), CALL(sceCtrlSetSamplingMode), CALL(sceCtrlGetSamplingMode), CALL(sceCtrlReadLatch), CALL(sceCtrlPeekLatch), CALL(sceCtrlSetIdleCancelThreshold), CALL(sceCtrlGetIdleCancelThreshold),
	CALL(sceRtcGetCurrentTick), CALL(sceRtcGetTickResolution), CALL(sceRtcGetCurrentClock), CALL(sceRtcGetCurrentClockLocalTime), CALL(sceRtcSetTick), CALL(sceRtcGetTick), CALL(sceRtcConvertUtcToLocalTime), CALL(sceRtcConvertLocalTimeToUTC), CALL(sceRtcGetDayOfWeek), CALL(sceRtcIsLeapYear), CALL(sceRtcGetDaysInMonth), CALL(sceRtcCheckValid), CALL(sceRtcCompareTick), CALL(sceRtcTickAddTicks), CALL(sceRtcTickAddMicroseconds), CALL(sceRtcTickAddSeconds), CALL(sceRtcTickAddMinutes), CALL(sceRtcTickAddHours), CALL(sceRtcTickAddDays), CALL(sceRtcTickAddWeeks), CALL(sceRtcSetTime_t), CALL(sceRtcGetTime_t), CALL(sceRtcGetAccumulativeTime),
	CALL(sceKernelLibcTime), CALL(sceKernelLibcClock), CALL(sceKernelLibcGettimeofday), CALL(sceKernelUtilsMt19937Init), CALL(sceKernelUtilsMt19937UInt), CALL(sceKernelUtilsSha1Digest), CALL(sceKernelDcacheWritebackAll), CALL(sceKernelDcacheWritebackInvalidateAll), CALL(sceKernelDcacheWritebackRange), CALL(sceKernelDcacheWritebackInvalidateRange), CALL(sceKernelDcacheInvalidateRange), CALL(sceKernelIcacheInvalidateAll), CALL(sceKernelIcacheInvalidateRange), CALL(sceKernelIcacheClearAll), CALL(sceKernelMemset), CALL(sceKernelMemcpy),
	CALL(sceKernelLoadModule), CALL(sceKernelLoadModuleByID), CALL(sceKernelStartModule), CALL(sceKernelStopModule), CALL(sceKernelUnloadModule), CALL(sceKernelSelfStopUnloadModule), CALL(sceKernelStopUnloadSelfModule), CALL(sceKernelGetModuleId), CALL(sceKernelGetModuleIdByAddress), CALL(sceKernelGetModuleIdList), CALL(sceKernelFindModuleByName), CALL(sceKernelQueryModuleInfo), CALL(sceKernelDevkitVersion), CALL(sceKernelSetCompiledSdkVersion), CALL(sceKernelSetCompilerVersion), CALL(sceKernelGetCompiledSdkVersion), CALL(sceKernelRegisterDefaultExceptionHandler), CALL(sceKernelPrintf), CALL(sceKernelRegisterKprintfHandler), CALL(sceKernelVolatileMemLock), CALL(sceKernelVolatileMemUnlock), CALL(sceKernelPowerTick), CALL(sceKernelPowerLock), CALL(sceKernelPowerUnlock),
	CALL(scePowerSetClockFrequency), CALL(scePowerSetCpuClockFrequency), CALL(scePowerSetBusClockFrequency), CALL(scePowerGetCpuClockFrequency), CALL(scePowerGetCpuClockFrequencyInt), CALL(scePowerGetCpuClockFrequencyFloat), CALL(scePowerGetBusClockFrequency), CALL(scePowerGetBusClockFrequencyInt), CALL(scePowerGetBusClockFrequencyFloat), CALL(scePowerGetPllClockFrequencyInt), CALL(scePowerGetPllClockFrequencyFloat), CALL(scePowerRegisterCallback), CALL(scePowerUnregisterCallback), CALL(scePowerIsPowerOnline), CALL(scePowerIsBatteryExist), CALL(scePowerIsBatteryCharging), CALL(scePowerIsLowBattery), CALL(scePowerGetBatteryLifePercent), CALL(scePowerGetBatteryLifeTime), CALL(scePowerGetBatteryTemp), CALL(scePowerGetBatteryVolt), CALL(scePowerGetBatteryChargingStatus), CALL(scePowerTick), CALL(scePowerLock), CALL(scePowerUnlock),
	CALL(sceUtilitySavedataInitStart), CALL(sceUtilitySavedataGetStatus), CALL(sceUtilitySavedataUpdate), CALL(sceUtilitySavedataShutdownStart), CALL(sceUtilityMsgDialogInitStart), CALL(sceUtilityMsgDialogGetStatus), CALL(sceUtilityMsgDialogUpdate), CALL(sceUtilityMsgDialogShutdownStart), CALL(sceUtilityMsgDialogAbort), CALL(sceUtilityOskInitStart), CALL(sceUtilityOskGetStatus), CALL(sceUtilityOskUpdate), CALL(sceUtilityOskShutdownStart), CALL(sceUtilityNetconfInitStart), CALL(sceUtilityNetconfGetStatus), CALL(sceUtilityNetconfUpdate), CALL(sceUtilityNetconfShutdownStart),
	CALL(sceUtilityGetSystemParamInt), CALL(sceUtilityGetSystemParamString), CALL(sceUtilitySetSystemParamInt), CALL(sceUtilityLoadModule), CALL(sceUtilityUnloadModule), CALL(sceUtilityLoadAvModule), CALL(sceUtilityUnloadAvModule), CALL(sceUtilityLoadNetModule), CALL(sceUtilityUnloadNetModule),
	CALL(sceUmdCheckMedium), CALL(sceUmdActivate), CALL(sceUmdDeactivate), CALL(sceUmdGetDriveStat), CALL(sceUmdWaitDriveStat), CALL(sceUmdWaitDriveStatCB), CALL(sceUmdWaitDriveStatWithTimer), CALL(sceUmdGetErrorStat), CALL(sceUmdRegisterUMDCallBack), CALL(sceUmdUnRegisterUMDCallBack), CALL(sceUmdReplaceProhibit), CALL(sceUmdReplacePermit),
	CALL(sceWlanGetSwitchState), CALL(sceWlanDevIsPowerOn), CALL(sceWlanGetEtherAddr), CALL(sceNetInit), CALL(sceNetApctlInit), CALL(sceNetInetInit), CALL(sceNetApctlConnect), CALL(sceNetApctlGetState), CALL(sceNetInetSocket), CALL(sceImposeGetBatteryIconStatus), CALL(sceHprmIsHeadphoneExist), CALL(sceHprmIsRemoteExist), CALL(sceHprmPeekCurrentKey), CALL(sceOpenPSIDGetOpenPSID), { NULL }
};

/* ---- from the number of a call to its function */
#define MOST_CALLS 1024
static struct { void (*f)(void); u32 nid; const char *name; } table[MOST_CALLS]; static int calls, known; void sys_special(u32 n); void hle_after(void);
void hle_init(void) {
	static const Call *const all[] = { kernel_calls, io_calls, misc_calls, sound_calls, ge_calls };
	calls = SYS_FIRST; for (int k = 0; k < 5; k++) for (const Call *c = all[k]; c->name; c++, calls++) { u32 h[5]; sha1((const u8 *)c->name, strlen(c->name), h); table[calls].f = c->f; table[calls].name = c->name; table[calls].nid = __builtin_bswap32(h[0]); }
	known = calls;
}
int hle_find(u32 nid, const char *lib) {
	for (int i = SYS_FIRST; i < calls; i++) if (table[i].nid == nid) return i;
	if (calls == MOST_CALLS) return calls - 1; say("no function %08x of %s", nid, lib); table[calls].nid = nid; table[calls].name = "?"; return calls++;
}
int hle_own(void (*f)(void)) { for (int i = SYS_FIRST; i < calls; i++) if (table[i].f == f) return i; if (calls == MOST_CALLS) return 0; table[calls].f = f; table[calls].nid = 0; table[calls].name = "our own"; return calls++; }      /* for functions of the program that this machine does */
int hle_trace;
void hle_call(u32 n) {
	stats.calls++; if (n < SYS_FIRST) { sys_special(n); hle_after(); return; } if (n >= (u32)calls) return;
	if (!table[n].f) { static u8 said[MOST_CALLS]; if (!said[n]) { said[n] = 1; say("call of %08x(%x, %x, %x), which does nothing", table[n].nid, A0, A1, A2); } cpu.r[2] = 0; return; }
	if (hle_trace) { u32 a = A0, b = A1, c = A2, ra = cpu.r[31]; table[n].f(); say("%s(%x, %x, %x) = %x  from %x", table[n].name, a, b, c, cpu.r[2], ra); } else table[n].f();
	hle_after();
}

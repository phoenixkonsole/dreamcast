/* PROFILE=n: where the program is, 4000 times a second, during the 100 pictures before n; tests/profile.py puts names to it */
extern char _etext; static uint16_t *hits; static uint32_t hits_all, hits_jit;
static struct { uint32_t pr; int n; } callers[64];
static void sample(irq_t c, irq_context_t *x, void *a)
{
	timer_clear(TMU1); uint32_t p = x->pc & 0x1FFFFFFF; hits_all++;
	if (p >= 0x0C010000 && p < 0x0C110000) hits[(p - 0x0C010000) >> 4]++; else hits_jit++;
}
static void profile(void)
{
#ifdef J68_COUNT
	void j68_counted(int); if (pictures == PROFILE - 100 || pictures == PROFILE) j68_counted(pictures == PROFILE);
#endif
	if (pictures == PROFILE - 100) { hits = calloc(0x10000, 2); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (pictures != PROFILE) return;
	timer_stop(TMU1); printf("PROF all %lu jit %lu\n", (unsigned long)hits_all, (unsigned long)hits_jit);
	for (int i = 0; i < 0x10000; i++) if (hits[i] * 4000 > hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 16, hits[i]);
	printf("PROF end\n");
}

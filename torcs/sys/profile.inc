/* make PROFILE=1: where the time goes, 2000 looks a second. tools/profile.py names the places. (c) 2026 Pascal Papara, GPL v3 */
extern "C" char _executable_start, _etext;
static uint16_t prof_hits[65536];
static void prof_tick(irq_t, irq_context_t *c, void *)
{
	const uint32_t at = (CONTEXT_PC(*c) - 0x8c010000) >> 4;
	if (at < 65536 && prof_hits[at] < 65535) prof_hits[at]++;
	timer_clear(TMU1);
}
static void prof_start(void) { memset(prof_hits, 0, sizeof prof_hits); irq_set_handler(EXC_TMU1_TUNI1, prof_tick, 0); timer_prime(TMU1, 2000, 1); timer_start(TMU1); }
static void prof_stop(const char *what)
{
	timer_stop(TMU1);
	printf("PROF begin %s\n", what);
	for (int i = 0; i < 65536; i++) if (prof_hits[i] > 1) printf("PROF %x %d\n", 0x8c010000 + i * 16, prof_hits[i]);
	printf("PROF end\n");
}

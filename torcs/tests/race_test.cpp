/* Races on the PC, without any picture: race_test ARCHIVE... -- TRACK SECONDS [BOTS] [LAPS]
   (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <time.h>
#include "../sys/race.h"
#include "../sys/files.h"

static void *load(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) { perror(path); exit(1); }
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	rewind(f);
	void *b = aligned_alloc(32, (n + 63) & ~31L);
	if (fread(b, 1, n, f) != (size_t)n) exit(1);
	fclose(f);
	return b;
}

int main(int argc, char **argv)
{
	static const char *const cars[] = { "car1-stock1", "car1-stock1", "car1-trb1", "car2-trb1", "car3-trb1", "car4-trb1", "car5-trb1", "car6-trb1", "car7-trb1", "car1-trb3" };
	int i = 1, n = 5, laps = 2;
	for (; i < argc && strcmp(argv[i], "--"); i++) if (tc_mount(load(argv[i]))) { printf("%s is no archive\n", argv[i]); return 1; }
	if (argc < i + 3) return 2;
	const char *track = argv[i + 1];
	double seconds = atof(argv[i + 2]);
	if (argc > i + 3) n = atoi(argv[i + 3]);
	if (argc > i + 4) laps = atoi(argv[i + 4]);
	if (getenv("STEP")) sim_step = atof(getenv("STEP"));
	size_t before = mallinfo2().uordblks;
	if (race_track(track)) { printf("no track %s\n", track); return 1; }
	printf("%s: %s, %.0f m, %d segments, %zu KB\n", track, tc.track->name, tc.track->length, tc.track->nseg, (mallinfo2().uordblks - before) / 1024);
	Entry e[MOST_CARS] = {};
	for (int k = 0; k < n; k++) { e[k].bot = 9 - k % 10; strcpy(e[k].car, cars[e[k].bot]); }
	if (getenv("HUMAN")) { e[n - 1].human = 1; pads[0].gas = 0.6f; }
	if (race_begin(e, n, laps, RM_TYPE_RACE, 1)) { printf("no race\n"); return 1; }
	printf("race: %zu KB\n", (mallinfo2().uordblks - before) / 1024);
	clock_t t = clock();
	int out = 0;
	for (double at = 0; at < seconds && !race_over(); at += 1 / 60.0) {
		race_run(1 / 60.0);
		for (int k = 0; k < n; k++) if (!(tc.carList[k]._pos_X > -1e5f && tc.carList[k]._pos_X < 1e5f && tc.carList[k]._pos_Z > -1e3f)) { printf("car %d is lost at %.1f s\n", k, at); return 1; }
	}
	for (int k = 0; k < n; k++) {
		tCarElt *c = tc.s->cars[k];
		if (c->_state & RM_CAR_STATE_NO_SIMU) out++;
		printf("%2d %-12s laps %d best %.2f damage %d raced %.0f m top %.0f km/h state %x\n", c->_pos, c->_name, c->_laps - 1, (double)c->_bestLapTime, c->_dammage, (double)c->_distRaced, (double)c->_topSpeed * 3.6, c->_state);
	}
	printf("%.1f s of race in %.2f s\n", tc.s->currentTime, (double)(clock() - t) / CLOCKS_PER_SEC);
	float best = tc.s->cars[0]->_distRaced;
	race_end();
	race_no_track();
	printf("left: %zu KB\n", (mallinfo2().uordblks - before) / 1024);
	return best < 20 * (float)(seconds > 60 ? 60 : seconds) || out > n / 2;
}

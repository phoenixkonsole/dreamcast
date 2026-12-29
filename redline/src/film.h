/* Redline Atlas: films from the disc. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_FILM_H
#define RA_FILM_H
int film_play(const char *path, int (*stop)(void), void (*sound)(const void *data, uint32_t bytes, uint32_t rate), void (*poll)(void));     /* sound NULL: silence; 0: it was shown */
#endif

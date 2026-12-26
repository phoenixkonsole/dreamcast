/*
 * Films and sound files as web pages have them: MP4 with everything in one
 * file, MP3. Reads them in order through a window in memory.
 * (c) 2026 Pascal Papara, GPL v2. Also builds on a PC, see browser/tests/media.sh.
 */
#ifndef MEDIA_H
#define MEDIA_H

#include "yt_net.h"

struct media_at {               /* a place in the lists of a track */
	uint32_t n;                                     /* sample */
	uint32_t chunk, in_chunk, stsc, stts, stts_left, ctts, ctts_left;
	int64_t offset, time;
	bool search;                                    /* MP3: any frame from here on */
};

struct media_sample { int64_t offset, time; uint32_t size; };

struct media_track {
	bool there;
	enum { MEDIA_H264, MEDIA_AAC, MEDIA_MP3 } codec;
	struct yt_track t;                              /* parts: where one can start */
	struct media_at *points;                        /* the same places */
	struct media_at at, ahead;                      /* next to play, next that is not here */
	/* lists in the head of the file */
	const uint8_t *stsz, *stco, *stsc, *stts, *ctts, *stss;
	uint32_t samples, size, chunks, stscs, sttss, cttss, stsss;
	bool wide;
	int64_t end;                                    /* MP3: of the file */
};

struct media {
	const char *url;
	struct yt_get get;
	uint8_t *data;                                  /* the window */
	size_t room;
	int64_t from, got, total;                       /* what of the file is in it; -1: not known */
	bool memory;                                    /* all of the file is there */
	int tries;
	uint64_t retry;
	uint8_t *head;
	struct media_track v, a;
	const char *error;                              /* "kind", "size", "order", "memory", or of the network */
};

/* 1: ready, 0: call it again after yt_poll(), -1: see error */
int media_open(struct media *m, uint64_t now);
/* a file in memory (stays with the caller) */
bool media_open_memory(struct media *m, const uint8_t *data, size_t size);
bool media_feed(struct media *m, uint64_t now);         /* false: see error */
/* 1: there, 0: not yet, -1: the end */
int media_peek(struct media *m, struct media_track *t, struct media_sample *s);
void media_next(struct media *m, struct media_track *t);
const uint8_t *media_bytes(const struct media *m, const struct media_sample *s);
/* moves a track; media_seek() afterwards */
void media_to(struct media_track *t, int point);
void media_seek(struct media *m);
int media_loaded(struct media *m, struct media_track *t);       /* milliseconds */
void media_free(struct media *m);
#endif

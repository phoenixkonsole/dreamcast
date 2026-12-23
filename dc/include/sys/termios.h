/*
 * Doom 3 Dreamcast port - minimal <sys/termios.h>.
 *
 * newlib's <termios.h> includes this header, which KallistiOS does not
 * provide. The Dreamcast has no terminal: the console runs over the serial
 * link / dc-tool. tcgetattr() therefore fails with ENOTTY, and
 * engine/neo/sys/posix/posix_main.cpp disables its terminal support, which
 * it already handles.
 */
#ifndef DC_SYS_TERMIOS_H
#define DC_SYS_TERMIOS_H

#include <errno.h>

typedef unsigned int	tcflag_t;
typedef unsigned char	cc_t;
typedef unsigned int	speed_t;

#define NCCS		16
#define VMIN		6
#define VTIME		5

#define ISIG		0x0001
#define ICANON		0x0002
#define ECHO		0x0008
#define INPCK		0x0010
#define ISTRIP		0x0020

#define TCSANOW		0
#define TCSADRAIN	1
#define TCSAFLUSH	2

struct termios {
	tcflag_t	c_iflag;
	tcflag_t	c_oflag;
	tcflag_t	c_cflag;
	tcflag_t	c_lflag;
	cc_t		c_cc[NCCS];
};

static inline int tcgetattr( int fd, struct termios *t ) {
	(void)fd; (void)t;
	errno = ENOTTY;
	return -1;
}

static inline int tcsetattr( int fd, int action, const struct termios *t ) {
	(void)fd; (void)action; (void)t;
	errno = ENOTTY;
	return -1;
}

#endif /* DC_SYS_TERMIOS_H */

/* struct timeval with both the POSIX and the AROS names (AROS: aros/types/timeval_s.h), in newlib's layout */
#ifndef _SYS__TIMEVAL_H_
#define _SYS__TIMEVAL_H_
#include <sys/_types.h>
#ifndef _SUSECONDS_T_DECLARED
typedef __suseconds_t suseconds_t;
#define _SUSECONDS_T_DECLARED
#endif
#if !defined(__time_t_defined) && !defined(_TIME_T_DECLARED)
typedef _TIME_T_ time_t;
#define __time_t_defined
#define _TIME_T_DECLARED
#endif
#ifndef _TIMEVAL_DEFINED
#define _TIMEVAL_DEFINED
__extension__ struct timeval {
    union { time_t tv_sec; unsigned int tv_secs; };
    union { suseconds_t tv_usec; unsigned int tv_micro; };
};
#endif
#endif

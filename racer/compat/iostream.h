// the old name of a header the sources of 2002 ask for; they print with qdbg
#ifndef COMPAT_IOSTREAM_H
#define COMPAT_IOSTREAM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <new>
// Racer brings its own ones, with another result than those of the C library
#define strupr racer_strupr
#define strlwr racer_strlwr
// enough of a stream for the operators that nobody calls
class ostream { public: template<class T> ostream &operator<<(T){ return *this; } };
class istream;
#endif

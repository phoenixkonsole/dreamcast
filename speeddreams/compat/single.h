/* Put in front of every file with physics or drivers (-include). The FPU of the SH4 is fast with single precision only, but the
   sources count in double in many places. After the headers, whose structures keep their double clocks, double becomes float.
   (c) 2026 Pascal Papara, GPL v3 */
#ifndef SD_SINGLE_H
#define SD_SINGLE_H
#include "config.h"
#include <math.h>
#include <float.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include <portability.h>
#include <tgf.h>
#include <track.h>
#include <car.h>
#include <raceman.h>
#include <robot.h>
#include <robottools.h>
#include <timeanalysis.h>
#include <teammanager.h>
#include <SOLID/solid.h>
#define PI 3.14159265358979323846f
#undef M_PI
#define M_PI 3.14159265358979323846f
#undef M_PI_2
#define M_PI_2 1.57079632679489661923f
#undef M_PI_4
#define M_PI_4 .78539816339744830962f
#ifndef SD_DOUBLE
#define double float
#endif
#endif

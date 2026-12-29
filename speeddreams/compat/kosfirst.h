/* before files that use KallistiOS and Speed Dreams together: both have a vec3f. (c) 2026 Pascal Papara, GPL v3 */
#include "config.h"
#define vec3f kos_vec3f
#define vec3f_t kos_vec3f_t
#include <kos.h>
#undef vec3f
#undef vec3f_t

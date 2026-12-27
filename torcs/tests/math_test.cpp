/* sys/fastmath.h against the C library. (c) 2026 Pascal Papara, GPL v3 */
#define TC_MATH_TEST
#include <stdio.h>
#include "../sys/fastmath.h"
int main(void)
{
	double s = 0, c = 0, a = 0, e = 0;
	for (int i = -200000; i <= 200000; i++) {
		const float x = i * 1e-4f;
		s = fmax(s, fabs(tc_sin(x) - sin((double)x)));
		c = fmax(c, fabs(tc_cos(x) - cos((double)x)));
		a = fmax(a, fabs(tc_atan2(sinf(x), cosf(x)) - atan2((double)sinf(x), (double)cosf(x))));
		e = fmax(e, fabs(tc_exp(x) / exp((double)x) - 1));
	}
	printf("sin %.1e cos %.1e atan2 %.1e exp %.1e\n", s, c, a, e);
	if (tc_floor(-1.5f) != -2 || tc_ceil(-1.5f) != -1 || tc_floor(2) != 2 || tc_ceil(2.1f) != 3 || tc_atan2(0, -1) < 3.14f) return 1;
	return s > 2e-6 || c > 2e-6 || a > 3e-6 || e > 2e-6;
}

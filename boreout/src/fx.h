/* Boreout DC: sparks, glass, smoke, traces of tyres, lights, signs on the road. GPL v3 */
#ifndef BD_FX_H
#define BD_FX_H
void fx_clear(void);
void fx_tick(void);              /* once a step of the rules, after it */
void fx_crash(void);             /* the blow of the last crash once more */
void fx_draw(void);              /* called by render_frame */
int  fx_sign(void);              /* the sign for the next bend: 1 left, 2 right, 12 both ways, 0 none */
#endif

/* (c) 2026 Pascal Papara, GPL v3 */
#ifndef NOISE_H
#define NOISE_H
void noise_init(void);
void noise_effect(const char *name);
void noise_music(const char *name);                     /* the file with this name and .PRM on the disc, again and again; "" or no file: quiet */
#endif

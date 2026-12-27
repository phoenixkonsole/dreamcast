// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef SOUND_H
#define SOUND_H
enum { SOUND_START,SOUND_SHIFT,SOUND_MISS,SOUNDS };
void sound_init(const char *dir);
void sound_car(int slot,const char *folder,float rpm);  // rpm: speed of the engine in the sample
void sound_free(void);                                  // the cars
void sound_engine(int voice,int slot,float rpm,int volume,int pan);     // volume 0 stops it
void sound_skid(int voice,int slot,int volume,int pan);
void sound_once(int which,int volume,int pan);
void sound_quiet(void);
#endif

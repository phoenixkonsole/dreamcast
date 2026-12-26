// Sound effects on the channels of the sound chip. GNU GPL v2.
//
// The converter (tools/sedc) packs sounds to 4 bit ADPCM. On the console they
// lie in the 2 MB of the AICA, which also mixes them; the PC build unpacks
// them for the mixer of the engine.
#ifndef SAM_SOUND_H
#define SAM_SOUND_H

unsigned Sam_SoundAlloc(int bytes);                 // 0: no room
void Sam_SoundUpload(unsigned at, const void *data, int bytes);  // both multiples of 32
void Sam_SoundFree(unsigned at);

// once for each mix: all voices that should be heard now
void Sam_VoicesBegin(void);
void Sam_Voice(unsigned serial, unsigned at, int samples, int from, bool loop, float rate, float left, float right);
void Sam_VoicesEnd(void);

// 3 dB below the full volume of the chip, big fights are too much for it otherwise
inline int Sam_ChipVolume(float loud) { return loud >= 1 ? 180 : static_cast<int>(loud * 180); }

// `history` and `step` start as 0 and 127
void Sam_UnpackSound(const unsigned char *from, short *to, int samples, int &history, int &step);

#endif

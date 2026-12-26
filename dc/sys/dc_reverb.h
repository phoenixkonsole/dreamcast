#ifndef __DC_REVERB_H__
#define __DC_REVERB_H__

/*
	Program for the signal processor of the sound chip (AICA): the echo of a
	room. Eight feedback delays with two passes each to thicken them, four for
	the left side and four for the right one (after Schroeder and Moorer).
	The voices send to mixer input 0, the echo leaves on effect outputs 0 and 1.

	Only arithmetic in here, so that the host can check it.
*/

const int REVERB_STEPS		= 128;
const int REVERB_WORDS		= 16 * 1024;	// delay memory, 16 bits each
const int REVERB_COMBS		= 8;
const int REVERB_MADRS		= 64;

struct reverbProgram_t {
	unsigned short	mpro[REVERB_STEPS][4];
	unsigned short	madrs[REVERB_MADRS];
	unsigned short	coef[REVERB_STEPS];
};

void	DC_ReverbProgram( reverbProgram_t &p );
// seconds until it has faded by 60 dB, damping of high tones 0..1, loudness 0..1
void	DC_ReverbCoefs( reverbProgram_t &p, float seconds, float damping, float level );

#endif

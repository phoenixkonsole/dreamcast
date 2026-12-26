/*
===========================================================================

Doom 3 GPL Source Code

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

===========================================================================
*/

#ifndef __SND_DC_H__
#define __SND_DC_H__

/*
	Dreamcast port: sound with the sound chip (AICA).

	The PC version decodes and hands everything to OpenAL. Here the sounds are
	ready made ADPCM in one file (tools/d3dc/d3dc/sounds.py), the chip decodes
	and mixes. idSoundWorldLocal works out loudness and direction as always
	and calls DC_AddVoice for what can be heard; the loudest get a voice.

	snd_dc.cpp decides, dc/sys/dc_sound.cpp talks to chip and disc.
*/

class idSoundChannel;
class idSoundSample;
class idSoundWorldLocal;
class idRenderWorld;

// collects what is audible in this frame, ears: loudness left and right
void	DC_AddVoice( idSoundChannel *chan, float volume, const float ears[2], float speed );
// While another part of the map is loaded: what sounds goes on although its
// entity is gone. If the new part has the same loop, it takes the voice over.
void	DC_HoldSounds( bool hold );
// the echo of the place of the listener, once per frame; w: idSoundWorldLocal
void	DC_Reverb( idSoundWorldLocal &w, idRenderWorld *rw );
// difference between highest and lowest sample / 256 at this place
int		DC_Loudness( idSoundSample *sample, int offset44kHz );

const int SND_VOICES	= 28;		// short sounds, in sound memory
const int SND_STREAMS	= 6;		// long ones, read while they play

// ---- the hardware

struct sndPart_t {
	unsigned int	sector;
	int				skip;			// bytes before the ADPCM
	int				bytes;
};

// file: as opened by the engine. Returns the number of sounds.
int				SndHw_Open( const char *file );
void			SndHw_Shutdown( void );
void			SndHw_Index( int num, unsigned int entry[4] );
unsigned int	SndHw_Alloc( int bytes );				// 0: no room
void			SndHw_Free( unsigned int address );
int				SndHw_Available( void );				// in one piece
int				SndHw_Byte( unsigned int address );
// in the background; false: too many are waiting
bool			SndHw_Load( unsigned int address, unsigned int sector, int bytes, volatile bool *loading );
bool			SndHw_Idle( void );						// no load is waiting

// volume 0..255, pan 0 (left) .. 255
void			SndHw_Play( int voice, unsigned int address, int samples, bool loop, int rate, int volume, int pan, bool echo );
// voices from SND_VOICES on: part 0 once from offset on, then part 1 again and again if it has bytes
void			SndHw_Stream( int voice, const sndPart_t parts[2], int offset, int rate, int volume, int pan, bool echo );
bool			SndHw_Started( int voice );				// the first data of a stream has arrived
void			SndHw_Change( int voice, int rate, int volume, int pan );
void			SndHw_Stop( int voice );
// seconds until the echo has faded, damping of high tones 0..1, loudness 0..1
void			SndHw_Reverb( float seconds, float damping, float level );

#endif /* !__SND_DC_H__ */

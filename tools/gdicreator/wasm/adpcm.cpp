/*
 * Doom 3 Dreamcast port - sounds for the AICA.
 *
 * adpcm IN OUT: IN holds any number of .ogg and .wav files, each as a 32 bit
 * size and its bytes. OUT gets for each one: rate, samples, size of the
 * loudness curve (32 bit each, rate 0 if the file could not be read), the
 * curve and the samples as mono 4 bit Yamaha ADPCM, low nibble first.
 * 44.1 kHz becomes 22.05 kHz, stereo becomes mono.
 *
 * The curve has one byte for 1024 samples at 44.1 kHz: the distance between
 * the highest and the lowest sample / 256. Lights flicker by it.
 *
 * Licensed under the GPL v3 like the engine it belongs to. The ADPCM step
 * follows ymz_codec.c by superctr (public domain).
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "../../../engine/neo/sound/stb_vorbis.h"

typedef std::vector<float> samples_t;

static uint32_t Get32( const uint8_t *p ) {
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool ReadOgg( const uint8_t *data, int size, samples_t &out, int &rate ) {
	stb_vorbis *v = stb_vorbis_open_memory( data, size, NULL, NULL );
	if ( !v ) {
		return false;
	}
	const stb_vorbis_info info = stb_vorbis_get_info( v );
	rate = info.sample_rate;
	float **ch;
	int n;
	while ( ( n = stb_vorbis_get_frame_float( v, NULL, &ch ) ) > 0 ) {
		for ( int i = 0; i < n; i++ ) {
			float s = 0;
			for ( int c = 0; c < info.channels; c++ ) {
				s += ch[c][i];
			}
			out.push_back( s / info.channels * 32767.0f );
		}
	}
	stb_vorbis_close( v );
	return true;
}

static bool ReadWav( const uint8_t *data, int size, samples_t &out, int &rate ) {
	int channels = 0, bits = 0;
	for ( int64_t p = 12; p + 8 <= size; ) {
		const uint8_t *c = data + p;
		int64_t n = Get32( c + 4 );
		if ( n > size - p - 8 ) {
			n = size - p - 8;
		}
		if ( !memcmp( c, "fmt ", 4 ) && n >= 16 ) {
			channels = c[10];
			rate = Get32( c + 12 );
			bits = c[22];
			if ( c[8] != 1 ) {
				return false;
			}
		} else if ( !memcmp( c, "data", 4 ) ) {
			if ( channels < 1 || ( bits != 16 && bits != 8 ) ) {
				return false;
			}
			const int step = channels * bits / 8;
			for ( int64_t i = 0; i + step <= n; i += step ) {
				float s = 0;
				for ( int k = 0; k < channels; k++ ) {
					const uint8_t *q = c + 8 + i + k * bits / 8;
					s += bits == 16 ? (int16_t)( q[0] | q[1] << 8 ) : ( q[0] - 128 ) * 256;
				}
				out.push_back( s / channels );
			}
			return true;
		}
		p += 8 + n + ( n & 1 );
	}
	return false;
}

// half the rate, with a windowed sinc against the frequencies that no longer fit
static void Halve( samples_t &s ) {
	const int REACH = 24;
	float k[2 * REACH + 1], sum = 0;
	for ( int i = -REACH; i <= REACH; i++ ) {
		const float x = i * 0.47f * (float)M_PI;
		k[i + REACH] = ( i ? sinf( x ) / x : 1.0f ) * ( 0.5f + 0.5f * cosf( i * (float)M_PI / ( REACH + 1 ) ) );
		sum += k[i + REACH];
	}
	samples_t out( ( s.size() + 1 ) / 2 );
	for ( int64_t i = 0; i < (int64_t)out.size(); i++ ) {
		float v = 0;
		for ( int j = -REACH; j <= REACH; j++ ) {
			const int64_t at = i * 2 + j;
			if ( at >= 0 && at < (int64_t)s.size() ) {
				v += s[at] * k[j + REACH];
			}
		}
		out[i] = v / sum;
	}
	s.swap( out );
}

static void Encode( const samples_t &in, std::vector<uint8_t> &out ) {
	static const int next[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };
	int history = 0, step = 127;
	out.assign( ( in.size() + 1 ) / 2, 0 );
	for ( size_t i = 0; i < in.size(); i++ ) {
		const int d = (int)lrintf( in[i] < -32768.0f ? -32768.0f : in[i] > 32767.0f ? 32767.0f : in[i] ) - history;
		int n = abs( d ) * 4 / step;
		if ( n > 7 ) {
			n = 7;
		}
		int diff = ( 1 + 2 * n ) * step >> 3;
		if ( diff > 32767 ) {
			diff = 32767;
		}
		history += d < 0 ? -diff : diff;
		history = history < -32768 ? -32768 : history > 32767 ? 32767 : history;
		step = step * next[n] >> 8;
		step = step < 127 ? 127 : step > 24576 ? 24576 : step;
		out[i / 2] |= ( n | ( d < 0 ? 8 : 0 ) ) << ( i & 1 ) * 4;
	}
}

int main( int argc, char **argv ) {
	if ( argc != 3 ) {
		fprintf( stderr, "adpcm IN OUT\n" );
		return 1;
	}
	FILE *in = fopen( argv[1], "rb" );
	FILE *out = fopen( argv[2], "wb" );
	if ( !in || !out ) {
		fprintf( stderr, "cannot open the files\n" );
		return 1;
	}
	uint8_t head[4];
	while ( fread( head, 4, 1, in ) == 1 ) {
		std::vector<uint8_t> file( Get32( head ) );
		if ( file.empty() || fread( file.data(), file.size(), 1, in ) != 1 ) {
			fprintf( stderr, "input ends too early\n" );
			return 1;
		}
		samples_t s;
		int rate = 0;
		bool ok = false;
		if ( file.size() > 44 && !memcmp( file.data(), "OggS", 4 ) ) {
			ok = ReadOgg( file.data(), file.size(), s, rate );
		} else if ( file.size() > 44 && !memcmp( file.data(), "RIFF", 4 ) ) {
			ok = ReadWav( file.data(), file.size(), s, rate );
		}
		if ( s.empty() || rate < 4000 ) {
			ok = false;
			s.clear();
		}
		while ( ok && rate > 32000 ) {
			Halve( s );
			rate /= 2;
		}
		std::vector<uint8_t> curve, data;
		for ( size_t block = 0; ok; block++ ) {
			const size_t a = (size_t)( block * 1024.0 * rate / 44100 );
			const size_t b = (size_t)( ( block + 1 ) * 1024.0 * rate / 44100 );
			if ( a >= s.size() ) {
				break;
			}
			float lo = s[a], hi = s[a];
			for ( size_t i = a; i < b && i < s.size(); i++ ) {
				lo = s[i] < lo ? s[i] : lo;
				hi = s[i] > hi ? s[i] : hi;
			}
			const float v = ( hi - lo ) / 256;
			curve.push_back( v > 255 ? 255 : (uint8_t)v );
		}
		Encode( s, data );
		const uint32_t h[3] = { ok ? (uint32_t)rate : 0, (uint32_t)s.size(), (uint32_t)curve.size() };
		fwrite( h, sizeof( h ), 1, out );
		fwrite( curve.data(), 1, curve.size(), out );
		fwrite( data.data(), 1, data.size(), out );
	}
	return fclose( out ) == 0 ? 0 : 1;
}

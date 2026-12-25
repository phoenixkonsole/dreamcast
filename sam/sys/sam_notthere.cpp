// What the first game does not need and the program does without.
void FatalError( const char *strFormat, ...);

// skeletal models and terrain, see NOTTHERE in the Makefile
extern "C" void SamNotThere(void) { FatalError( "This level needs a part of the engine that is not in this program"); }

// The names of C++ functions are never shown: 60 KB of libstdc++ less.
extern "C" char *__cxa_demangle( const char *, char *, unsigned *, int *status) { if( status) *status = -2;  return 0; }

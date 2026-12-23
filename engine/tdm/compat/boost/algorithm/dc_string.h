// Dreamcast port: the string functions of Boost that The Dark Mod uses.
#pragma once
#include <ctype.h>
#include <string.h>
#include <string>
#include <vector>
namespace boost {
namespace algorithm {
struct is_any_of {
	std::string set;
	explicit is_any_of( const std::string &s ) : set( s ) {}
	bool operator()( char c ) const { return set.find( c ) != std::string::npos; }
};
enum token_compress_mode_type { token_compress_off, token_compress_on };
template<class List, class Pred>
void split( List &out, const std::string &in, Pred pred, token_compress_mode_type mode = token_compress_off ) {
	out.clear();
	std::string part;
	for ( size_t i = 0; i < in.size(); i++ ) {
		if ( !pred( in[i] ) ) {
			part += in[i];
			continue;
		}
		out.insert( out.end(), part );
		part.clear();
		while ( mode == token_compress_on && i + 1 < in.size() && pred( in[i + 1] ) ) {
			i++;
		}
	}
	out.insert( out.end(), part );
}
template<class Pred>
void trim_if( std::string &s, Pred pred ) {
	size_t a = 0, b = s.size();
	while ( a < b && pred( s[a] ) ) {
		a++;
	}
	while ( b > a && pred( s[b - 1] ) ) {
		b--;
	}
	s = s.substr( a, b - a );
}
inline void trim( std::string &s ) {
	trim_if( s, []( char c ) { return isspace( (unsigned char)c ) != 0; } );
}
inline std::string to_lower_copy( std::string s ) {
	for ( size_t i = 0; i < s.size(); i++ ) {
		s[i] = (char)tolower( (unsigned char)s[i] );
	}
	return s;
}
inline void to_lower( std::string &s ) {
	s = to_lower_copy( s );
}
inline bool iends_with( const std::string &s, const std::string &end ) {
	return s.size() >= end.size() && to_lower_copy( s.substr( s.size() - end.size() ) ) == to_lower_copy( end );
}
inline bool ilexicographical_compare( const std::string &a, const std::string &b ) {
	return to_lower_copy( a ) < to_lower_copy( b );
}
}
}

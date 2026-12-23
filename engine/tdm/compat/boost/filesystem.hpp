// Dreamcast port: a disc holds one installed mission. Installing, moving and
// downloading missions finds no files here and changes none.
#pragma once
#include <stdexcept>
#include <string>
namespace boost {
namespace filesystem {
class path {
	std::string s;
public:
	path() {}
	path( const char *p ) : s( p ) {}
	path( const std::string &p ) : s( p ) {}
	path &operator/=( const path &p ) {
		if ( !s.empty() && s[s.size() - 1] != '/' ) {
			s += '/';
		}
		s += p.s;
		return *this;
	}
	path operator/( const path &p ) const { path r( *this ); r /= p; return r; }
	const std::string &string() const { return s; }
	const std::string &file_string() const { return s; }
	path leaf() const { const size_t i = s.rfind( '/' ); return i == std::string::npos ? *this : path( s.substr( i + 1 ) ); }
	path filename() const { return leaf(); }
	path parent_path() const { const size_t i = s.rfind( '/' ); return i == std::string::npos ? path() : path( s.substr( 0, i ) ); }
	path branch_path() const { return parent_path(); }
	const char *c_str() const { return s.c_str(); }
	bool empty() const { return s.empty(); }
	bool operator==( const path &p ) const { return s == p.s; }
	bool operator<( const path &p ) const { return s < p.s; }
};
struct filesystem_error : public std::runtime_error {
	filesystem_error() : std::runtime_error( "file system" ) {}
};
class directory_iterator {
	path p;
public:
	directory_iterator() {}
	explicit directory_iterator( const path & ) {}
	const path &operator*() const { return p; }
	const path *operator->() const { return &p; }
	directory_iterator &operator++() { return *this; }
	bool operator==( const directory_iterator & ) const { return true; }
	bool operator!=( const directory_iterator & ) const { return false; }
};
inline bool exists( const path & ) { return false; }
inline bool is_directory( const path & ) { return false; }
inline bool remove( const path & ) { return false; }
inline unsigned remove_all( const path & ) { return 0; }
inline bool create_directory( const path & ) { return false; }
inline bool create_directories( const path & ) { return false; }
inline void rename( const path &, const path & ) {}
inline void copy_file( const path &, const path & ) {}
inline unsigned file_size( const path & ) { return 0; }
inline std::string extension( const path &p ) {
	const std::string f = p.leaf().string();
	const size_t i = f.rfind( '.' );
	return i == std::string::npos ? std::string() : f.substr( i );
}
}
}

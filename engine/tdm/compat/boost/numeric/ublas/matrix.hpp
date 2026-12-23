// Dreamcast port: the matrix of Boost as far as The Dark Mod uses it.
#pragma once
#include <algorithm>
#include <vector>
namespace boost {
namespace numeric {
namespace ublas {
template<class T>
class matrix {
	size_t rows, cols;
	std::vector<T> v;
public:
	matrix() : rows( 0 ), cols( 0 ) {}
	size_t size1() const { return rows; }
	size_t size2() const { return cols; }
	std::vector<T> &data() { return v; }
	void resize( size_t r, size_t c, bool preserve = true ) {
		std::vector<T> n( r * c );
		for ( size_t i = 0; preserve && i < std::min( r, rows ); i++ ) {
			for ( size_t k = 0; k < std::min( c, cols ); k++ ) {
				n[i * c + k] = v[i * cols + k];
			}
		}
		v.swap( n );
		rows = r;
		cols = c;
	}
	T &operator()( size_t r, size_t c ) { return v[r * cols + c]; }
	const T &operator()( size_t r, size_t c ) const { return v[r * cols + c]; }
};
}
}
}

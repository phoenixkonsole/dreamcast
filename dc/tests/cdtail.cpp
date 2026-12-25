// Reads /cd/t/<size>, files whose byte i is i * 7 + size, into an aligned
// buffer: some end just before a sector does. See sys/dc_cdwait.cpp.
#include <kos.h>
#include <malloc.h>

int main() {
	dbgio_dev_select( "scif" );
	static const int sizes[] = { 4096, 4095, 4080, 4065, 4064, 2047, 2017, 6143, 5000, 100000 };
	unsigned char *buffer = (unsigned char *)memalign( 32, 100032 );
	for ( int size : sizes ) {
		char name[32];
		sprintf( name, "/cd/t/%d", size );
		printf( "[CD] %d ...\n", size );
		file_t f = fs_open( name, O_RDONLY );
		int got = 0, wrong = 0;
		for ( int n; got < size && ( n = fs_read( f, buffer + got, size - got ) ) > 0; ) {
			got += n;
		}
		for ( int i = 0; i < got; i++ ) {
			wrong += buffer[i] != (unsigned char)( i * 7 + size );
		}
		fs_close( f );
		printf( "[CD] %d: read %d, wrong %d\n", size, got, wrong );
	}
	printf( "[CD] done\n" );
	for ( ;; ) {
		thd_sleep( 1000 );
	}
}

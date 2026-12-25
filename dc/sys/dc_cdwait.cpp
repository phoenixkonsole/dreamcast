// The file system of KallistiOS (fs_iso9660) waits for the last bytes of a file
// until syscall_gdrom_dma_check() no longer says 1. If they are also the last
// ones of the sector, the whole command is over by then and the answer can stay
// 1 for ever: files of 2048 n - 1 to 2048 n - 31 bytes. Seen in Flycast. The
// index of the disc is read that way, and its size depends on the mission.
// Linked with --wrap, see the Makefile.
#include <dc/cdrom.h>
#include <dc/syscalls.h>

extern "C" int __real_syscall_gdrom_dma_check( gdc_cmd_hnd_t hnd, size_t *size );

extern "C" int __wrap_syscall_gdrom_dma_check( gdc_cmd_hnd_t hnd, size_t *size ) {
	int state = __real_syscall_gdrom_dma_check( hnd, size );
	// G1 DMA status: never while data is still on its way
	if ( state == 1 && !( *(volatile unsigned *)0xa05f7418 & 1 ) ) {
		cd_cmd_chk_status_t status;
		const int command = syscall_gdrom_check_command( hnd, &status );
		if ( command == CD_CMD_COMPLETED || command == CD_CMD_NOT_FOUND ) {
			*size = 0;
			state = 0;
		}
	}
	return state;
}

/* The ARM60 with Opera's interpreter, one instruction after the other: for tests of everything else. */
#include "machine.h"
#include "opera_arm.h"
void cpu_run(void) { while(cpu_left > 0) cpu_left -= opera_arm_execute(); }
void machine_code_written(uint32_t at, uint32_t bytes) { (void)at; (void)bytes; }

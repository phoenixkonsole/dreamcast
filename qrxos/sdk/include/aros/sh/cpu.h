#ifndef AROS_SH_CPU_H
#define AROS_SH_CPU_H
/* AROS's description of the processor for the SH-4 (little endian), after aros/arm/cpu.h.
 * NOTE: This file must compile *without* any other header! */
#define AROS_CPU_SH                14
typedef unsigned int cpuid_t;
typedef unsigned int cpumask_t;
#define AROS_STACK_GROWS_DOWNWARDS 1
#define AROS_BIG_ENDIAN            0
#define AROS_SIZEOFULONG           4
#define AROS_SIZEOFPTR             4
#define AROS_WORDALIGN             2
#define AROS_LONGALIGN             4
#define AROS_QUADALIGN             4
#define AROS_PTRALIGN              4
#define AROS_IPTRALIGN             4
#define AROS_DOUBLEALIGN           4
#define AROS_WORSTALIGN            16
#define AROS_STACKALIGN            8
#define NO_LINEAR_VARARGS          1
#define AROS_SLOWSTACKTAGS         1
#define AROS_SLOWSTACKMETHODS      1
#define AROS_SLOWSTACKHOOKS        1
#define AROS_SLOWSTACKFORMAT       1
#define AROS_32BIT_TYPE            int
#define AROS_FAST_BPTR             1
#define AROS_FAST_BSTR             1
#define __stackparm
#define AROS_SIG_ATOMIC_T          int
#define AROS_SIG_ATOMIC_MIN        (-0x7fffffff-1)
#define AROS_SIG_ATOMIC_MAX        0x7fffffff
#define AROS_ALIGN(x)              (((x)+AROS_WORSTALIGN-1)&-AROS_WORSTALIGN)
#define AROS_STACKSIZE             40960
#define __AROS_LH_BASE(basetype,basename)   basetype basename
#define __AROS_LP_BASE(basetype,basename)   void *
#define __AROS_LC_BASE(basetype,basename)   basename
#define __AROS_LD_BASE(basetype,basename)   basetype
#define __AROS_LHA(type,name,reg)     type name
#define __AROS_LPA(type,name,reg)     type
#define __AROS_LCA(type,name,reg)     name
#define __AROS_LDA(type,name,reg)     type
#define __AROS_UFHA(type,name,reg)    type name
#define __AROS_UFPA(type,name,reg)    type
#define __AROS_UFCA(type,name,reg)    name
#define __AROS_UFDA(type,name,reg)    type
#define __AROS_LHA2(type,name,reg1,reg2)     type name
#define __AROS_LPA2(type,name,reg1,reg2)     type
#define __AROS_LCA2(type,name,reg1,reg2)     name
#define __AROS_LDA2(type,name,reg1,reg2)     type
#define __AROS_LH_PREFIX
#define __AROS_LP_PREFIX
#define __AROS_LC_PREFIX
#define __AROS_LD_PREFIX
#define __AROS_UFH_PREFIX
#define __AROS_UFP_PREFIX
#define __AROS_UFC_PREFIX
#define __AROS_UFD_PREFIX
#define AROS_SWAP_BYTES_LONG_CPU(l)     __builtin_bswap32(l)
#define AROS_SWAP_BYTES_WORD_CPU(l)     __builtin_bswap16(l)
#endif

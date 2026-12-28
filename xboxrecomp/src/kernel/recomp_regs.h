/**
 * recomp_regs.h - Android, PC Linux: the guest's registers in one thread-local struct.
 *
 * In a library loaded at run time each thread-local variable costs a call of the
 * linker's resolver in every function that uses it (18% of Call of Duty 3's game
 * thread). As fields of one variable they cost one call a function. The generated
 * code names them through the macros; the toolkit's own names are aliases of the
 * fields, made where the struct is defined (xbox_memory_layout.c).
 */
#ifndef RECOMP_REGS_H
#define RECOMP_REGS_H
#include <stddef.h>
#include <stdint.h>

#ifndef RECOMP_XMM_DEFINED
#define RECOMP_XMM_DEFINED
typedef union RecompXmm {
    float    f[4];
    double   d[2];
    uint32_t u[4];
    int32_t  i[4];
    uint64_t q[2];
} RecompXmm;
#endif

/* The x87 stack is addressed by a pointer, not by an index modulo 8: the compiler then knows that st(0) and
 * st(1) are two places and keeps them in registers. A title's pushes and pops balance; what a lifting error leaves
 * behind is brought back to the middle in kernel_thunk_dispatch. The slot is a struct so that no guest store
 * (recomp_guest in recomp_types.h) can be one. Each thread's pointer is set where it starts (recomp_fp_init). */
#if defined(__ANDROID__) || (defined(__linux__) && defined(__x86_64__))
#define RECOMP_FP_SP 1
#define RECOMP_FP_SLOTS 128
typedef struct recomp_fp_slot { double v; } recomp_fp_slot;
#define recomp_fp_init() ((void)(g_recomp_regs.r_fp_sp = g_recomp_regs.r_fp_stack + RECOMP_FP_SLOTS / 2))
#endif

typedef struct recomp_regs {        /* r_: the generated code has macros named eax, esp... */
    uint32_t r_eax, r_ecx, r_edx, r_ebx, r_esp, r_ebp, r_esi, r_edi;
    uint32_t r_seh_ebp, r_fs_base, r_eflags;
#ifdef RECOMP_FP_SP
    int r_df, r_fp_cmp;
    recomp_fp_slot *r_fp_sp;
#else
    int r_df, r_fp_top, r_fp_cmp;
#endif
    uint16_t r_fp_control_word, r_fp_cc;
#ifdef RECOMP_FP_SP
    recomp_fp_slot r_fp_stack[RECOMP_FP_SLOTS];
#else
    double r_fp_stack[8];
#endif
    RecompXmm r_xmm[8];
} recomp_regs;
extern __thread recomp_regs g_recomp_regs;

#endif

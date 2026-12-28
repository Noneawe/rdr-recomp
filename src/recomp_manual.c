/**
 * Manual function overrides and ICALL diagnostics
 *
 * This file provides:
 *   - recomp_lookup_manual()  : intercept specific Xbox VAs with hand-written code
 *   - recomp_icall_fail_log() : log when an indirect call target can't be resolved
 *   - ICALL trace ring buffer  : globals used by the RECOMP_ICALL macro
 *
 * The recomp pipeline generates an auto-dispatch table (recomp_lookup) that
 * resolves most function addresses. recomp_lookup_manual() is called FIRST,
 * giving you a chance to override any function with a custom implementation.
 *
 * Common reasons to add manual overrides:
 *   - Trace a function to understand call flow (wrap the generated version)
 *   - Fix a function the lifter translated incorrectly
 *   - Stub out a function that crashes (return early, set eax to a safe value)
 *   - Redirect a function to a native implementation (e.g., skip CRT init)
 *   - Intercept D3D/audio calls for custom rendering or sound
 */

#include <stdio.h>
#include <execinfo.h>
#include "recomp_env.h"
#include "recomp_types.h"
#include <stdint.h>
#include <stddef.h>   /* ptrdiff_t */

/* ── ICALL trace ring buffer ───────────────────────────────── */

/*
 * These globals are written by the RECOMP_ICALL macro (defined in
 * recomp_types.h) every time an indirect call is dispatched. When a
 * crash occurs, the VEH handler or recomp_icall_fail_log() can dump
 * the last 16 call targets to help you trace what happened.
 *
 * The runtime owns them: xbox_kernel defines all three in
 * src/kernel/xbox_memory_layout.c, and recomp_types.h declares them extern.
 * Declare, do not define -- a definition here as well is a duplicate symbol,
 * and a project copied from this template failed to link on all three:
 *
 *   xbox_memory_layout.obj : error LNK2005: g_icall_count already defined
 *                            in recomp_manual.obj
 */
extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;
extern volatile uint64_t g_icall_count;

typedef void (*recomp_func_t)(void);

/* ── Register state (defined in xbox_memory_layout.c) ──────── */

extern ptrdiff_t g_xbox_mem_offset;

/* Functions translated after the full run (config/extra_functions.py); absent after a clean regeneration. */
extern void (*recomp_lookup_extra(uint32_t va))(void) __attribute__((weak));

/* ── Manual function overrides ─────────────────────────────── */

/* Microsoft's exp, sinh, cosh and tanh jump through a table into code that shares the caller's stack frame, which the
 * lifter leaves out. The C library's versions stand in for the table's entries: x is st(0), the result goes there,
 * infinities included. The caller's error byte stays 0, no error. */
#include <math.h>
#define CRT_MATH(name) static void crt_##name(void) \
    { fp_top() = name(fp_top()); g_esp += 4; }
CRT_MATH(exp)
CRT_MATH(sinh)
CRT_MATH(cosh)
CRT_MATH(tanh)
static void crt_same(void) { g_esp += 4; }      /* sinh(0), tanh(0); all four of a NaN */

recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    switch (xbox_va) {
    case 0x0018E339u: case 0x0018E469u: return crt_exp;
    case 0x002CDD94u: case 0x002CDE08u: return crt_sinh;
    case 0x002CDDE6u: case 0x002CDE15u: return crt_cosh;
    case 0x002CDDADu: case 0x002CDE35u: return crt_tanh;
    case 0x0018D224u: case 0x0018D23Au: return crt_same;
    default: return recomp_lookup_extra ? (recomp_func_t)recomp_lookup_extra(xbox_va) : NULL;
    }
}

/* ── ICALL failure logging ─────────────────────────────────── */

/*
 * Called when RECOMP_ICALL cannot resolve a target address.
 * This usually means one of:
 *   - A vtable dispatch to an address not in the dispatch table
 *   - A function pointer loaded from uninitialized or corrupt memory
 *   - A kernel thunk address that the bridge doesn't handle
 *
 * During early bring-up you will see many of these. Most are harmless
 * (the ICALL macro pops the dummy return address and continues).
 * Focus on the ones that cause crashes or incorrect behavior.
 */
void recomp_icall_fail_log(uint32_t va)
{
    fprintf(stderr, "[ICALL] Failed to resolve VA 0x%08X (total calls: %llu)\n",
            va, (unsigned long long)g_icall_count);

    /* Dump last 16 call targets from the ring buffer */
    fprintf(stderr, "  Recent ICALL targets:\n");
    for (int i = 0; i < 16; i++) {
        int idx = (g_icall_trace_idx - 16 + i) & 15;
        if (g_icall_trace[idx])
            fprintf(stderr, "    [%2d] 0x%08X\n", i, g_icall_trace[idx]);
    }
    fflush(stderr);
    {
        static int traces;
        void *pc[16];
        if (traces++ < 4) {             /* who: the functions' own names, from -rdynamic */
            fprintf(stderr, "  guest esp %08X: %08X %08X %08X %08X\n", g_esp, MEM32(g_esp), MEM32(g_esp + 4),
                    MEM32(g_esp + 8), MEM32(g_esp + 12));
            fflush(stderr);
            backtrace_symbols_fd(pc, backtrace(pc, 16), 2);
        }
    }
}

/* An indirect call whose target is not code: a null or wild function pointer.
 *
 * Skipping these is right -- calling a data address is worse -- but skipping
 * them *silently* is not. They almost always arrive inside a loop, so the
 * symptom is a hang with no output rather than a diagnosable null vtable call.
 *
 * Rate-limited per address: a spin can produce millions of these, and the
 * useful information is which addresses occur, not how often.
 */
void recomp_icall_not_code_log(uint32_t va)
{
    enum { SLOTS = 16 };
    static uint32_t seen[SLOTS];
    static uint64_t hits[SLOTS];
    static int count;
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    /* Report at 1, 10, 100, 1000 ... rather than once. A single line says a
     * wild pointer was skipped; the progression says it is being skipped in a
     * loop, which is the difference between a curiosity and the reason the
     * title is hung. */
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }
    fprintf(stderr, "[ICALL] target 0x%08X is not code -- skipped %llu time(s) "
                    "(null or wild function pointer, at call #%llu)\n",
            va, (unsigned long long)hits[i],
            (unsigned long long)g_icall_count);
    fflush(stderr);
}

/* ── Untranslated instructions ───────────────────────────────────────────
 *
 * The lifter emits RECOMP_UNIMPL(text, va) at every instruction it has no
 * translation for, in place of the bare comment it used to leave. The
 * instruction is still a no-op; this only stops the omission being silent.
 * RECOMP_UNIMPL_TRAP=1 aborts at the first hit, at the guest address of the
 * cause rather than wherever the damage surfaces. */
#include <stdlib.h>

void recomp_unimpl(const char *text, uint32_t va)
{
    static int printed;
    const char *trap = recomp_env(RENV_UNIMPL_TRAP);
    int stop = trap && *trap && *trap != '0';

    if (printed < 50 || stop) {
        printed++;
        fprintf(stderr,
                "[UNIMPL] untranslated instruction REACHED: `%s` at 0x%08X"
                " (a no-op; set RECOMP_DEBUG=unimpl_trap to stop here)\n",
                text, va);
        fflush(stderr);
    }
    if (stop) abort();
}

/* Bink's timer thread reads two handles from a block that its creator (sub_0038B150) fills in only after starting
 * it. One console core ran the creator on; here both run at once and the thread waited on garbage. So the block
 * starts zeroed and the thread waits for the last of them. Wrapped by the linker (CMakeLists.txt). */
#include <string.h>
#include <unistd.h>
extern void __real_sub_002932C0(void);
void __wrap_sub_002932C0(void)          /* malloc(size) */
{
    int bink = MEM32(g_esp) == 0x0038B158u;

    __real_sub_002932C0();
    if (bink && g_eax)
        memset((void *)XBOX_PTR(g_eax), 0, 0x24);
}

extern void __real_sub_0038B0E0(void);
void __wrap_sub_0038B0E0(void)          /* thread(block) */
{
    uint32_t block = MEM32(g_esp + 4);

    while (!__atomic_load_n((uint32_t *)XBOX_PTR(block + 8), __ATOMIC_ACQUIRE))
        usleep(200);
    __real_sub_0038B0E0();
}

/* Every thread starts with its x87 stack empty (recomp_regs.h). */
#include <errno.h>
#include <pthread.h>
struct start { void *(*fn)(void *); void *arg; };
static void *thread_start(void *p)
{
    struct start s = *(struct start *)p;

    free(p);
    recomp_fp_init();
    return s.fn(s.arg);
}

extern int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg)
{
    struct start *s = malloc(sizeof *s);
    int e;

    if (!s)
        return EAGAIN;
    *s = (struct start){ fn, arg };
    if ((e = __real_pthread_create(t, a, thread_start, s)))
        free(s);
    return e;
}

__attribute__((constructor)) static void main_thread_start(void) { recomp_fp_init(); }

/* DirectSound's worker (called from 0x003A34A1, config/dsound_worker.sed). It walks the lists of voices to update and
 * to free without the lock its other code takes: on the console it is the more urgent thread of one CPU, so no one can
 * be half way through deleting a voice. Here the game's thread can, and the worker called into a destroyed one. */
extern void sub_003A2DAA(void);
void xbox_DispatchGateEnter(void);
void xbox_DispatchGateLeave(void);
void dsound_worker(void)
{
    xbox_DispatchGateEnter();
    sub_003A2DAA();
    xbox_DispatchGateLeave();
}

/* RDR_ARGS="unlockall invulnerable": the title's own command line switches, which a retail console never gave it.
 * Its two parsers get main's argc and argv: this is the first, called from 0x00011151, and the second takes them
 * from main's frame, 0x128 bytes up. */
extern uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);
extern void __real_sub_00083FD0(void);
void __wrap_sub_00083FD0(void)
{
    const char *e = getenv("RDR_ARGS");
    uint32_t mem, n = 1, at = 256, in = 0;

    if (e && *e && strlen(e) < 1024 && (mem = xbox_HeapAlloc(4096, 16)) != 0) {
        memset((void *)XBOX_PTR(mem), 0, 4096);
        MEM32(mem) = mem + 255;                 /* argv[0]: "" */
        for (; *e; e++) {
            if (*e == ' ') { in = 0; at++; continue; }
            if (!in) {
                if (n == 60) break;
                MEM32(mem + 4 * n++) = mem + at; in = 1;
                MEM8(mem + at++) = '-';
            }
            MEM8(mem + at++) = (uint8_t)*e;
        }
        fprintf(stderr, "[RDR] %u start parameters\n", n - 1);
        MEM32(g_esp + 4) = MEM32(g_esp + 0x12C) = n;
        MEM32(g_esp + 8) = MEM32(g_esp + 0x130) = mem;
    }
    __real_sub_00083FD0();
}

# The generated code's x87 stack goes through the macros of recomp_types.h (RECOMP_FP_SP in recomp_regs.h).
/^    #define fp_push(v) do {/d
/^        g_fp_top = (g_fp_top + 7u) & 7u; \\$/d
/^        g_fp_stack\[g_fp_top\] = _fp_value; } while (0)$/d
/^    #define fp_\(pop\|top\|st\|st1\)(/d
/^ *#undef fp_\(push\|pop\|top\|st\|st1\)$/d
s/g_fp_stack\[(g_fp_top + \([0-7]\)) & 7\]/fp_st(\1)/g
s/(g_fp_top & 7u)/RECOMP_FP_TOS/g
# D3DXMatrixMultiply empties its four values with ffree and lets TOP come round modulo 8: four pops here. Only that
# form is in the game; build/fpbal.py finds a function whose pushes and pops do not balance.
s|^\( *\)/\* \(ffree st([0-3])\): tags are not modelled \*/$|\1fp_pop(); /* \2 */|
# emms empties the x87 stack too; the WMA decoder's FFT leaves three values on it every time and counts on that.
s|(void)0; /\* emms - empty MMX state \*/|recomp_fp_init(); /* emms */|

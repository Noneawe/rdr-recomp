# DirectSound's worker takes the one-CPU gate: dsound_worker() in src/recomp_manual.c.
s|RECOMP_ABI_CALL(0x003A2DAAu, sub_003A2DAA);|{ extern void dsound_worker(void); RECOMP_ABI_CALL(0x003A2DAAu, dsound_worker); }|

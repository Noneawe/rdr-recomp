/* The NV2A's video overlay (PVIDEO), see nv2a_overlay.c. */
#ifndef NV2A_OVERLAY_H
#define NV2A_OVERLAY_H
#include <stddef.h>
#include <stdint.h>
/* From the nv2a-ack thread: shows a new overlay image, answers STOP. */
void nv2a_overlay_tick(void *regs, ptrdiff_t guest);
uint32_t nv2a_overlay_pixel(const uint8_t *row, uint32_t x);
#endif

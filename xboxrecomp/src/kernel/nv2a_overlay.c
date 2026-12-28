/* PVIDEO, the NV2A's video overlay: a YUY2 image the display unit shows over
 * the framebuffer. A title that plays its films through D3D's UpdateOverlay
 * neither draws nor flips meanwhile, so each new overlay image becomes a frame
 * of its own here, and EnableOverlay(FALSE) (write STOP, wait for BUFFER to
 * read 0) gets its answer.
 *
 * shortcut: the image is put on black, one picture of 640x480; the color key
 * (menus drawn over a film) needs the framebuffer under it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "nv2a_overlay.h"
#include "recomp_env.h"
#include "nv2a_pb_state.h"
#include "nv2a_backend_common.h"
#include "kernel_pause.h"
#include "platform/host_time.h"

#define PV_BUFFER   0x8700u     /* bit 0: buffer 0 is in use */
#define PV_STOP     0x8704u
#define PV_OFFSET   0x8920u
#define PV_SIZE_IN  0x8928u
#define PV_POINT_IN 0x8930u
#define PV_POINT_OUT 0x8948u
#define PV_SIZE_OUT 0x8950u
#define PV_FORMAT   0x8958u
#define PV_TAKEN    0x80000000u /* ours, in BUFFER: this image is on screen already */
#define OUT_W 640
#define OUT_H 480

extern void xbox_FramebufferWindowPresentPixels(const void *px, uint32_t w, uint32_t h,
                                                uint32_t pitch, uint32_t bpp);

/* RECOMP_FB_DUMP: every 150th image too, as <prefix>_film<n>.bmp (nothing is drawn, so the renderer's dumps are black). */
static void dump(const uint32_t *px)
{
    static unsigned n;
    const char *prefix = recomp_env(RENV_FB_DUMP);
    uint8_t h[54] = { 'B', 'M' };
    uint32_t v[] = { 54 + OUT_W * OUT_H * 4, 0, 54, 40, OUT_W, (uint32_t)-OUT_H, 1u | 32u << 16 };
    char path[512];
    FILE *f;

    if (!prefix || !*prefix || n++ % 150)
        return;
    snprintf(path, sizeof path, "%s_film%05u.bmp", prefix, n - 1);
    if (!(f = fopen(path, "wb")))
        return;
    memcpy(h + 2, v, sizeof v);
    fwrite(h, 1, sizeof h, f);
    fwrite(px, 4, OUT_W * OUT_H, f);
    fclose(f);
}

static uint8_t clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v; }

/* One YUY2 pixel of a row to X8R8G8B8, BT.601. */
uint32_t nv2a_overlay_pixel(const uint8_t *row, uint32_t x)
{
    const uint8_t *q = row + (x & ~1u) * 2;
    int y = 298 * (q[(x & 1) * 2] - 16) + 128, u = q[1] - 128, v = q[3] - 128;

    return 0xFF000000u | (uint32_t)clamp8((y + 409 * v) >> 8) << 16
         | (uint32_t)clamp8((y - 100 * u - 208 * v) >> 8) << 8
         | clamp8((y + 516 * u) >> 8);
}

/* A title that writes to the displayed buffer with the CPU and never flips (Midtown Madness 3's loading screen): once
 * no flip has come for 100 ms, that buffer goes to the window whenever its bytes change.
 *
 * shortcut: 640x480 with 32 bits, as the overlay above; take the size from AvSetDisplayMode for another mode. */
volatile uint32_t nv2a_front_buffer;     /* AvSetDisplayMode's */
static void front_tick(ptrdiff_t guest)
{
    uint32_t start = nv2a_front_buffer & 0x03FFFFFFu;
    static uint64_t looked, silent, shown;
    const struct nv2a_pb_backend *be = nv2a_pb_get_backend();
    uint64_t now = xbox_HostNowNs(), flip, hash;
    const uint8_t *px;

    if (now - looked < 33000000u || !xbox_HostFlipTimes(&flip, 1) || now - flip < 100000000u)
        return;
    looked = now;
    if (!start || start + OUT_W * OUT_H * 4u > 0x04000000u)
        return;
    if (silent != flip && be && be->sync_guest)     /* what the GPU drew there last is under the CPU's pixels */
        be->sync_guest(start, OUT_W * 4, OUT_W, OUT_H);
    px = (const uint8_t *)((uintptr_t)(0x80000000u | start) + guest);
    hash = nv2a_tex_hash(px, OUT_W * OUT_H * 4, NV2A_TEX_HASH_SEED);
    if (silent == flip && hash != shown)
        xbox_FramebufferWindowPresentPixels(px, OUT_W, OUT_H, OUT_W * 4, 4);
    silent = flip;
    shown = hash;
}

void nv2a_overlay_tick(void *regs, ptrdiff_t guest)
{
#define R(o) (*(volatile uint32_t *)((char *)regs + (o)))
    static uint32_t *px;
    static uint32_t last_format;
    uint32_t in, out, at, w, h, x0, ox, oy, ow, oh, pitch, base, x, y;

    if (R(PV_STOP) & 1u) {
        R(PV_BUFFER) = 0;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        R(PV_STOP) = 0;
        return;
    }
    if (R(PV_BUFFER) != 1u) {
        if (!R(PV_BUFFER))
            front_tick(guest);
        return;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    base = 0x80000000u | (R(PV_OFFSET) & 0x03FFFFFFu);
    in = R(PV_SIZE_IN); out = R(PV_SIZE_OUT); at = R(PV_POINT_OUT);
    pitch = R(PV_FORMAT) & 0x1FFFu;
    x0 = (R(PV_POINT_IN) & 0x7FFFu) >> 4;
    w = in & 0x7FFu; h = in >> 16 & 0x7FFu;
    ox = at & 0xFFFu; oy = at >> 16 & 0xFFFu;
    ow = out & 0xFFFu; oh = out >> 16 & 0xFFFu;
    if (R(PV_FORMAT) != last_format) {
        last_format = R(PV_FORMAT);
        fprintf(stderr, "[OVERLAY] %ux%u from 0x%08X pitch %u to %ux%u at %u,%u, format 0x%08X%s\n",
                w, h, base, pitch, ow, oh, ox, oy, last_format,
                last_format & 0x100000u ? " (color key: not done)" : "");
    }
    __sync_bool_compare_and_swap((uint32_t *)((char *)regs + PV_BUFFER), 1u, 1u | PV_TAKEN);
    if (w <= x0 || !h || !ow || !oh || ox >= OUT_W || oy >= OUT_H || pitch < w * 2
            || (base & 0x03FFFFFFu) + (uint64_t)pitch * h > 0x04000000u)
        return;
    w -= x0;
    if (!px && !(px = malloc(OUT_W * OUT_H * 4)))
        return;
    memset(px, 0, OUT_W * OUT_H * 4);
    for (y = 0; y < oh && oy + y < OUT_H; y++) {
        const uint8_t *row = (const uint8_t *)((uintptr_t)base + guest) + (size_t)(y * h / oh) * pitch;
        for (x = 0; x < ow && ox + x < OUT_W; x++)
            px[(oy + y) * OUT_W + ox + x] = nv2a_overlay_pixel(row, x0 + x * w / ow);
    }
    xbox_FramebufferWindowPresentPixels(px, OUT_W, OUT_H, OUT_W * 4, 4);
    dump(px);
#undef R
}

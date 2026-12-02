// shot.c - see shot.h
//
// Render targets are tiled, rotated (240 wide x 400/320 tall) RGBA8 buffers in
// VRAM. A display transfer (same as citro3d does to show a frame) converts one
// into a linear RGB8 copy in linear RAM: the copy's row r is screen column
// x = r, and within a row pixel i is screen row y = 239 - i, bytes B,G,R.
#include "shot.h"

#include <3ds.h>
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../gfx/gfx.h"
#include "log.h"
#include "save.h"

#define FB_SIDE 240   // the short side of both screens

static void put16(u8 *p, u16 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void put32(u8 *p, u32 v) { put16(p, (u16)v); put16(p + 2, (u16)(v >> 16)); }

static bool write_bmp(const char *path, const u8 *lin, int w, int h)
{
    // 24-bit BMP, bottom-up rows; w*3 is a multiple of 4 for 400 and 320.
    const int row = w * 3;
    u8 hdr[54];
    memset(hdr, 0, sizeof hdr);
    hdr[0] = 'B';
    hdr[1] = 'M';
    put32(hdr + 2, (u32)(54 + row * h));
    put32(hdr + 10, 54);
    put32(hdr + 14, 40);
    put32(hdr + 18, (u32)w);
    put32(hdr + 22, (u32)h);
    put16(hdr + 26, 1);
    put16(hdr + 28, 24);
    put32(hdr + 34, (u32)(row * h));
    u8 *buf = malloc((size_t)row * (size_t)h);
    if (!buf) return false;
    for (int y = 0; y < h; y++) {
        u8 *dst = buf + (size_t)(h - 1 - y) * (size_t)row;   // bottom-up
        for (int x = 0; x < w; x++) {
            const u8 *src = lin + ((size_t)x * FB_SIDE + (size_t)(FB_SIDE - 1 - y)) * 3;
            dst[x * 3 + 0] = src[0];   // B
            dst[x * 3 + 1] = src[1];   // G
            dst[x * 3 + 2] = src[2];   // R
        }
    }
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr &&
              fwrite(buf, 1, (size_t)row * (size_t)h, f) == (size_t)row * (size_t)h;
    if (f) ok = (fclose(f) == 0) && ok;
    free(buf);
    return ok;
}

static bool grab(C3D_RenderTarget *t, int w, const char *path)
{
    if (!t) return false;
    size_t bytes = (size_t)w * FB_SIDE * 3;
    u8 *lin = linearAlloc(bytes);
    if (!lin) return false;
    const u32 dim = GX_BUFFER_DIM(FB_SIDE, w);
    const u32 flags = GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) |
                      GX_TRANSFER_RAW_COPY(0) |
                      GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
                      GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
                      GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
    GSPGPU_FlushDataCache(lin, bytes);
    // Waits for the queued frame to finish first, then transfers synchronously.
    C3D_SyncDisplayTransfer((u32 *)t->frameBuf.colorBuf, dim, (u32 *)lin, dim, flags);
    GSPGPU_InvalidateDataCache(lin, bytes);
    bool ok = write_bmp(path, lin, w, FB_SIDE);
    linearFree(lin);
    return ok;
}

bool shot_capture(const char *name)
{
    save_init_dirs();
    char top[128], bot[128];
    snprintf(top, sizeof top, "sdmc:/skytiller/shots/%s_top.bmp", name);
    snprintf(bot, sizeof bot, "sdmc:/skytiller/shots/%s_bot.bmp", name);
    bool ok = grab(gfx_target_top(), TOP_W, top);
    ok = grab(gfx_target_bottom(), BOT_W, bot) && ok;
    log_printf("shot %s %s", name, ok ? "ok" : "FAILED");
    return ok;
}

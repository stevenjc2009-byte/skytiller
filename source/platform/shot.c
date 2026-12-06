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

#include "../core/bmp.h"
#include "../gfx/gfx.h"
#include "log.h"
#include "save.h"

#define FB_SIDE 240   // the short side of both screens

// The target as an upright 24-bit BMP in a malloc'd buffer (NULL = out of memory).
static u8 *grab(C3D_RenderTarget *t, int w, size_t *size)
{
    if (!t) return NULL;
    size_t bytes = (size_t)w * FB_SIDE * 3;
    u8 *lin = linearAlloc(bytes);
    if (!lin) return NULL;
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
    u8 *bmp = malloc(bmp_size(w, FB_SIDE));
    if (bmp) {
        bmp_from_screen(lin, w, FB_SIDE, bmp);
        *size = bmp_size(w, FB_SIDE);
    }
    linearFree(lin);
    return bmp;
}

static bool grab_to_file(C3D_RenderTarget *t, int w, const char *path)
{
    size_t size = 0;
    u8 *bmp = grab(t, w, &size);
    if (!bmp) return false;
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(bmp, 1, size, f) == size;
    if (f) ok = (fclose(f) == 0) && ok;
    free(bmp);
    return ok;
}

void *shot_top_bmp(size_t *size)
{
    return grab(gfx_target_top(), TOP_W, size);
}

bool shot_capture(const char *name)
{
    save_init_dirs();
    char top[128], bot[128];
    snprintf(top, sizeof top, "sdmc:/skytiller/shots/%s_top.bmp", name);
    snprintf(bot, sizeof bot, "sdmc:/skytiller/shots/%s_bot.bmp", name);
    bool ok = grab_to_file(gfx_target_top(), TOP_W, top);
    ok = grab_to_file(gfx_target_bottom(), BOT_W, bot) && ok;
    log_printf("shot %s %s", name, ok ? "ok" : "FAILED");
    return ok;
}

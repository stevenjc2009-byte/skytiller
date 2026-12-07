// gfx.c - see gfx.h
#include "gfx.h"

#include <3ds.h>
#include <stdio.h>

#include "draw.h"
#include "sprites.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../core/limits.h"

static const char *s_names[SHEET_COUNT] = { "parts", "fx", "ui", "font", "pmask" };
static C2D_SpriteSheet s_sheets[SHEET_COUNT];
static C2D_SpriteSheet s_parts_hi[SPR_PARTS_HI_SHEETS], s_fx_hi;   // same art, twice the pixels
static C2D_SpriteSheet s_mask_hi[SPR_MASK_HI_SHEETS];                // the paint masks, twice the pixels
static C3D_RenderTarget *s_top, *s_bot;
static u32 s_clear_top = 0xFF000000, s_clear_bot = 0xFF000000;

static void load_sheet(SheetId id)
{
    char path[64];
    snprintf(path, sizeof path, "romfs:/gfx/%s.t3x", s_names[id]);
    s_sheets[id] = C2D_SpriteSheetLoad(path);
    if (!s_sheets[id])
        log_printf("gfx: atlas %s missing or bad - continuing without it", path);
    else
        log_printf("gfx: atlas %s ok (%u images)", s_names[id],
                   (unsigned)C2D_SpriteSheetCount(s_sheets[id]));
}

static C2D_SpriteSheet load_sharp(const char *path, int want)
{
    C2D_SpriteSheet s = C2D_SpriteSheetLoad(path);
    if (s && (int)C2D_SpriteSheetCount(s) != want) {
        C2D_SpriteSheetFree(s);
        s = NULL;
    }
    log_printf("gfx: sharp atlas %s %s", path, s ? "ok" : "missing or bad - normal art used");
    for (int i = 0; s && i < want; i++) {
        // Report the normal sheet's size, so callers scale both sheets alike.
        Tex3DS_SubTexture *t = (Tex3DS_SubTexture *)C2D_SpriteSheetGetImage(s, (size_t)i).subtex;
        t->width /= 2;
        t->height /= 2;
    }
    return s;
}

bool gfx_init(void)
{
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
        log_printf("gfx: C3D_Init failed");
        return false;
    }
    if (!C2D_Init(C2D_DEFAULT_MAX_OBJECTS)) {
        log_printf("gfx: C2D_Init failed");
        return false;
    }
    C2D_Prepare();
    // Multiply tint: white tint = original texture colours; white glyphs take
    // the tint colour exactly.
    if (!C2D_SetTintMode(C2D_TintMult)) log_printf("gfx: init SetTintMode returned false");
    s_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    s_bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    if (!s_top || !s_bot) {
        log_printf("gfx: screen target creation failed");
        return false;
    }
    for (int i = 0; i < SHEET_COUNT; i++) load_sheet((SheetId)i);
    log_printf("gfx: linear free %u KB after the normal sheets", (unsigned)(linearSpaceFree() / 1024));
    for (int i = 0; i < SPR_PARTS_HI_SHEETS; i++) {
        char path[64];
        snprintf(path, sizeof path, "romfs:/gfx/partsh%d.t3x", i);
        s_parts_hi[i] = load_sharp(path, g_spr_parts_hi[i + 1] - g_spr_parts_hi[i]);
    }
    for (int i = 0; i < SPR_MASK_HI_SHEETS; i++) {
        char path[64];
        snprintf(path, sizeof path, "romfs:/gfx/pmaskh%d.t3x", i);
        s_mask_hi[i] = load_sharp(path, g_spr_mask_hi[i + 1] - g_spr_mask_hi[i]);
    }
    {
        int n = 0;
        for (int i = 0; i < SPR_FX_COUNT; i++) n += g_spr_fx_hi[i] >= 0;
        s_fx_hi = load_sharp("romfs:/gfx/fxh.t3x", n);
    }
    log_printf("gfx: linear free %u KB after the sharp sheets", (unsigned)(linearSpaceFree() / 1024));
    gfx_sheet_set_nearest(SHEET_FONT, true);
    return true;
}

void gfx_exit(void)
{
    for (int i = 0; i < SHEET_COUNT; i++) {
        if (s_sheets[i]) C2D_SpriteSheetFree(s_sheets[i]);
        s_sheets[i] = NULL;
    }
    for (int i = 0; i < SPR_PARTS_HI_SHEETS; i++) {
        if (s_parts_hi[i]) C2D_SpriteSheetFree(s_parts_hi[i]);
        s_parts_hi[i] = NULL;
    }
    for (int i = 0; i < SPR_MASK_HI_SHEETS; i++) {
        if (s_mask_hi[i]) C2D_SpriteSheetFree(s_mask_hi[i]);
        s_mask_hi[i] = NULL;
    }
    if (s_fx_hi) C2D_SpriteSheetFree(s_fx_hi);
    s_fx_hi = NULL;
    C2D_Fini();
    C3D_Fini();
}

C2D_SpriteSheet gfx_sheet(SheetId id)
{
    return ((unsigned)id < SHEET_COUNT) ? s_sheets[id] : NULL;
}

bool gfx_sharp_image(SheetId id, int idx, C2D_Image *out)
{
    if (id == SHEET_PARTS && idx >= 0 && idx < SPR_PARTS_COUNT) {
        for (int k = 0; k < SPR_PARTS_HI_SHEETS; k++)
            if (idx < g_spr_parts_hi[k + 1]) {
                if (!s_parts_hi[k]) return false;
                *out = C2D_SpriteSheetGetImage(s_parts_hi[k], (size_t)(idx - g_spr_parts_hi[k]));
                return true;
            }
    }
    if (id == SHEET_PMASK && idx >= 0 && idx < SPR_MASK_COUNT) {
        for (int k = 0; k < SPR_MASK_HI_SHEETS; k++)
            if (idx < g_spr_mask_hi[k + 1]) {
                if (!s_mask_hi[k]) return false;
                *out = C2D_SpriteSheetGetImage(s_mask_hi[k], (size_t)(idx - g_spr_mask_hi[k]));
                return true;
            }
    }
    if (id == SHEET_FX && idx >= 0 && idx < SPR_FX_COUNT && g_spr_fx_hi[idx] >= 0 && s_fx_hi) {
        *out = C2D_SpriteSheetGetImage(s_fx_hi, (size_t)g_spr_fx_hi[idx]);
        return true;
    }
    return false;
}

int gfx_sheet_count(SheetId id)
{
    C2D_SpriteSheet s = gfx_sheet(id);
    return s ? (int)C2D_SpriteSheetCount(s) : 0;
}

void gfx_sheet_set_nearest(SheetId id, bool nearest)
{
    C2D_SpriteSheet s = gfx_sheet(id);
    if (!s || C2D_SpriteSheetCount(s) == 0) return;
    // All images of an atlas share one texture.
    C2D_Image img = C2D_SpriteSheetGetImage(s, 0);
    GPU_TEXTURE_FILTER_PARAM f = nearest ? GPU_NEAREST : GPU_LINEAR;
    C3D_TexSetFilter(img.tex, f, f);
}

void gfx_set_clear_colors(u32 top, u32 bottom)
{
    s_clear_top = top;
    s_clear_bot = bottom;
}

// A pool / budget limit was hit since the last report: log it, at most once a second.
static void limits_log_poll(void)
{
    unsigned d, f;
    if (limit_report_due(timing_seconds(), &d, &f))
        log_printf("limit: draw objects refused %u, effects recycled %u (totals %u / %u)", d, f,
                   limit_total(LIM_DRAW), limit_total(LIM_FX));
}

void gfx_frame_begin(void)
{
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    draw_reset_count();
    limits_log_poll();
    C2D_TargetClear(s_top, s_clear_top);
    C2D_TargetClear(s_bot, s_clear_bot);
}

void gfx_begin_top(void) { C2D_SceneBegin(s_top); }
void gfx_begin_bottom(void) { C2D_SceneBegin(s_bot); }
// GPU command buffer words used by the biggest frame so far (a full buffer crashes; draw_reserve
// stops draws short of it). Logged when a frame sets a new record 5 % of the buffer above the last log.
static void cmdbuf_peak_poll(void)
{
    static unsigned s_peak, s_logged;
    unsigned used = (unsigned)gpuCmdBufOffset, size = (unsigned)gpuCmdBufSize;
    if (used > s_peak) s_peak = used;
    if (s_peak >= s_logged + size / 20) {
        s_logged = s_peak;
        log_printf("limit: gpu command buffer peak %u of %u words", s_peak, size);
    }
}

void gfx_frame_end(void)
{
    cmdbuf_peak_poll();
    C3D_FrameEnd(0);
}

C3D_RenderTarget *gfx_target_top(void) { return s_top; }
C3D_RenderTarget *gfx_target_bottom(void) { return s_bot; }

// gfx.h - citro2d/citro3d setup, both screen targets, frame begin/end and
// sprite atlases loaded from romfs:/gfx/<name>.t3x.
#ifndef SKY_GFX_H
#define SKY_GFX_H

#include <citro2d.h>
#include <stdbool.h>

#define TOP_W 400
#define TOP_H 240
#define BOT_W 320
#define BOT_H 240

typedef enum {
    SHEET_PARTS,   // romfs:/gfx/parts.t3x
    SHEET_FX,      // romfs:/gfx/fx.t3x
    SHEET_UI,      // romfs:/gfx/ui.t3x
    SHEET_FONT,    // romfs:/gfx/font.t3x
    SHEET_PMASK,   // romfs:/gfx/pmask.t3x: paint masks, one per part sprite with a hull (sprites.h g_spr_mask)
    SHEET_COUNT
} SheetId;

bool gfx_init(void);      // citro3d + citro2d + targets + all atlases
void gfx_exit(void);

// Atlas handle, or NULL if it failed to load (callers must handle NULL).
C2D_SpriteSheet gfx_sheet(SheetId id);
bool gfx_sharp_image(SheetId id, int idx, C2D_Image *out);   // 2x copy of a sprite, false if none
int gfx_sheet_count(SheetId id);          // 0 if missing
void gfx_sheet_set_nearest(SheetId id, bool nearest);

// Frame: gfx_frame_begin() -> gfx_begin_top() ... gfx_begin_bottom() ... gfx_frame_end().
void gfx_frame_begin(void);
void gfx_begin_top(void);
void gfx_begin_bottom(void);
void gfx_frame_end(void);

C3D_RenderTarget *gfx_target_top(void);
C3D_RenderTarget *gfx_target_bottom(void);

void gfx_set_clear_colors(u32 top, u32 bottom);

#endif

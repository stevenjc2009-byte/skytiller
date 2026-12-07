// builder_carry.c - dragging a placed part (or a whole loose piece) off the design: let go in
// the view = put it on a node, over the part picker = delete it, anywhere else = back it goes.
#include <math.h>
#include "builder.h"
#include "game.h"
#include "../sim/blueprint.h"
#include "../sim/blueprint_edit.h"
#include "../sim/blueprint_join.h"
#include "../platform/log.h"

static Craft s_snap;   // the design before the drag (put back when the part has nowhere to go)
static Craft s_held;   // the dragged part (+ what comes with it)

const Craft *bld_held(void) {
    return g_bld.carrying && !g_bld.carryWhole ? &s_held : NULL;
}

static int s_carryPushed;   // the drag took an undo snapshot
static int s_piece = -1;    // a loose piece is dragged: one of its parts, as numbered in s_snap
static float s_grabX, s_grabY;   // from the stylus to held part 0 when the piece was taken
static float s_freeX, s_freeY;   // how far the piece moves if it is let go now

// piece: take the whole loose piece `part` belongs to (its NOT JOINED tag was dragged).
static void carry_start(int part, int piece) {
    Craft *bp = &g_game.blueprint;
    if (part < 0 || part >= bp->nparts) return;
    int root[CRAFT_MAX_PARTS], cnt = 0;
    if (bpj_pieces(bp, root) > 1 && root[part] != bpj_main(bp)) {
        for (int i = 0; i < bp->nparts; i++) cnt += root[i] == root[part];
        if (cnt == 1) piece = 1;   // a loose piece of one part
    }
    s_piece = -1;
    s_snap = *bp;
    g_bld.sel = -1;
    g_bld.hover = -1;
    g_bld.overDel = 0;
    g_bld.ghostOn = 0;
    g_bld.gFree = 0;
    g_bld.carrying = 1;
    if (!piece && !bpe_can_detach(bp, part)) {   // the whole design: it stays until released
        g_bld.carryWhole = 1;
        g_bld.picked = bp->parts[part].def;
        g_bld.gFlip = bp->parts[part].flip;
        log_printf("builder: drag root (whole design)");
        return;
    }
    s_carryPushed = bld_undo_push();
    int n = piece ? bpe_detach_piece(bp, part, g_bld.sym, &s_held, NULL)
                  : bpe_detach(bp, part, g_bld.sym, &s_held, NULL);
    if (n <= 0) {
        if (s_carryPushed) bld_undo_discard();
        s_carryPushed = 0;
        g_bld.carrying = 0;
        return;
    }
    if (piece) {
        Vec2d at = camera_to_world(&g_bld.botCam, (float)g_bld.downX, (float)g_bld.downY);
        s_piece = part;
        s_grabX = s_held.parts[0].x - (float)at.x;
        s_grabY = s_held.parts[0].y - (float)at.y;
    }
    g_bld.carryWhole = 0;
    g_bld.picked = s_held.parts[0].def;
    bld_recompute_stats();   // nothing else moves, and the camera holds still (bld_update_cameras) while carrying
    log_printf("builder: drag %s %d %s (%d parts off) -> %d parts", piece ? "piece" : "part", part,
               g_parts[g_bld.picked].sprite, n, bp->nparts);
}

void bld_carry_start(int part) { carry_start(part, 0); }
void bld_carry_piece(int root) { carry_start(root, 1); }

// A dragged piece keeps its place under the stylus; with no node near it is simply put down there.
void bld_carry_ghost(float lx, float ly) {
    static Craft s_try;
    if (s_piece < 0) {
        bld_ghost_at(lx, ly);
        // no node near: a part taken off the design may be put down loose, a piece of its own (not when
        // symmetry took its twin too: the twin would be lost, or when the whole design is dragged)
        if (!g_bld.gValid && !g_bld.carryWhole && g_game.blueprint.nparts + s_held.nparts == s_snap.nparts &&
            bpe_can_park(&g_game.blueprint, &s_held, lx, ly)) {
            g_bld.gFree = 1;
            g_bld.gSx = lx;
            g_bld.gSy = ly;
        }
        return;
    }
    const Part *h = &s_held.parts[0];
    float near = 8.0f / g_bld.botCam.scale, x = lx + s_grabX, sx, sy;
    bld_ghost_at(x, ly + s_grabY);
    sx = g_bld.gSx;
    sy = g_bld.gSy;
    int node = g_bld.gValid;   // a node only when its place is close (long parts look far for one)
    if (node && fabsf(sx - x) < 3.0f * near && fabsf(sy - ly - s_grabY) < 3.0f * near) return;
    g_bld.gValid = 0;
    g_bld.gSy = ly + s_grabY;
    if (fabsf(x - h->x) < near) x = h->x;   // straight up / down
    else if (fabsf(x) < near) x = 0.0f;
    g_bld.gSx = x;
    s_freeX = x - h->x;
    s_freeY = ly + s_grabY - h->y;
    s_try = s_snap;
    g_bld.gFree = bpe_move_piece(&s_try, s_piece, s_freeX, s_freeY, g_bld.sym);
    if (g_bld.gFree || !node) return;
    g_bld.gValid = 1;   // no room here: the node after all
    g_bld.gSx = sx;
    g_bld.gSy = sy;
}

void bld_carry_end(int release) {
    Craft *bp = &g_game.blueprint;
    if (!g_bld.carrying) return;
    int whole = g_bld.carryWhole, del = g_bld.overDel, ok = 0, pushed = s_carryPushed;
    s_carryPushed = 0;
    int valid = g_bld.ghostOn && g_bld.gValid, loose = g_bld.ghostOn && g_bld.gFree;
    g_bld.carrying = g_bld.carryWhole = g_bld.overDel = 0;
    g_bld.picked = -1;
    g_bld.ghostOn = 0;
    if (release && del) {   // let go over the part picker: delete it
        if (whole) {        // the root takes the whole rocket: ask first, like CLEAR
            g_bld.modal = BM_CLEAR;
            log_printf("builder: drag delete root -> clear?");
            return;
        }
        bld_after_edit();
        log_printf("builder: drag delete -> %d parts, %d pieces", bp->nparts, bpj_pieces(bp, NULL));
        return;
    }
    if (release && !whole && valid) {
        int n0 = bp->nparts;
        int idx = bpe_graft(bp, &s_held, g_bld.gParent, g_bld.gAttach, g_bld.gOff, g_bld.sym);
        if (idx >= 0) {
            float x = bp->parts[idx].x;   // the join may re-order the parts
            ok = 1;
            bld_after_edit();
            if (g_bld.sym && (g_bld.gAttach == ATT_SIDE_L || g_bld.gAttach == ATT_SIDE_R) &&
                fabsf(x) > 0.01f && bp->nparts - n0 == s_held.nparts)
                bld_toast("NO ROOM FOR THE TWIN", 1);
            log_printf("builder: drag drop -> part %d, %d parts, %d pieces", idx, bp->nparts,
                       bpj_pieces(bp, NULL));
        }
    }
    if (release && !whole && !valid && loose && s_piece < 0) {   // put down loose, anywhere clear
        int idx = bpe_park(bp, &s_held, g_bld.gSx, g_bld.gSy);
        if (idx >= 0) {
            ok = 1;
            bld_after_edit();   // joins it when it touches a node
            log_printf("builder: drag park -> part %d, %d parts, %d pieces", idx, bp->nparts, bpj_pieces(bp, NULL));
        }
    }
    if (release && !whole && !valid && loose && s_piece >= 0) {
        *bp = s_snap;
        if (fabsf(s_freeX) < 0.05f && fabsf(s_freeY) < 0.05f) release = 0;   // not really moved
        else {
            bpe_move_piece(bp, s_piece, s_freeX, s_freeY, g_bld.sym);
            ok = 1;
            bld_after_edit();
            log_printf("builder: piece moved %.2f %.2f, %d pieces", (double)s_freeX, (double)s_freeY,
                       bpj_pieces(bp, NULL));
        }
    }
    if (ok) return;
    if (!whole) *bp = s_snap;   // nowhere to go: it goes back where it was
    if (pushed) bld_undo_discard();   // nothing changed: no undo step
    bld_after_edit();
    if (release) bld_toast(s_piece >= 0 ? "NO ROOM THERE" : "NO FREE NODE THERE", 1);
    log_printf("builder: drag returned");
}

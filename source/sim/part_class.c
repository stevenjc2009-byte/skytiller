// part_class.c - see part_class.h.
#include <math.h>
#include <stdio.h>
#include "part_class.h"

static const float k_w[PSZ_COUNT] = { 0.6f, 1.2f, 2.0f, 3.0f };
static const char *const k_ws[PSZ_COUNT] = { "0.6", "1.2", "2", "3" };

float part_class_width(int cls) { return cls >= 0 && cls < PSZ_COUNT ? k_w[cls] : 0.0f; }

int part_class_of(float w) {
    for (int c = 0; c < PSZ_COUNT; c++)
        if (fabsf(w - k_w[c]) <= PSZ_TOL) return c;
    return -1;
}

void part_joints(int def, PartJoints *j) {
    const PartDef *d = &g_parts[def];
    j->side = (d->nodes & (NODE_RADIAL | NODE_SHELL)) != 0;
    j->hasTop = !j->side && (d->nodes & NODE_TOP) && d->topW > 0.0f;
    j->hasBot = !j->side && (d->nodes & NODE_BOTTOM) && d->kind != PK_ENGINE && d->kind != PK_SRB;
    j->topW = d->topW;
    j->botW = d->botW > 0.0f ? d->botW : d->w;
    j->topCls = j->hasTop ? part_class_of(j->topW) : -1;
    j->botCls = j->hasBot ? part_class_of(j->botW) : -1;
}

int part_size_rank(int def) {
    PartJoints j;
    int c;
    part_joints(def, &j);
    if (j.side) return PSZ_SIDE;
    if (g_parts[def].kind == PK_ADAPTER && j.topCls >= 0 && j.botCls >= 0)
        return j.topCls > j.botCls ? j.topCls : j.botCls;
    c = (g_parts[def].kind == PK_POD || !j.hasTop) ? j.botCls : j.topCls;
    if (c < 0) c = j.hasTop ? j.topCls : j.botCls;
    return c >= 0 ? c : PSZ_COUNT - 1;
}

int part_size_label(int def, const Part *p, char *out, int len) {
    PartJoints j;
    part_joints(def, &j);
    if (j.side) return snprintf(out, (size_t)len, "SIDE MOUNT");
    if (p && (p->sizeW > 0.0f || p->sizeH > 0.0f) && part_resizable(def)) {   // resized: its width x length
        int c = part_class_of(part_w(p));
        if (c >= 0) return snprintf(out, (size_t)len, "SIZE %d (%s x %.1f m)", c, k_ws[c], (double)part_h(p));
        return snprintf(out, (size_t)len, "%.1f x %.1f m", (double)part_w(p), (double)part_h(p));
    }
    if (j.hasTop && j.hasBot && j.topCls >= 0 && j.botCls >= 0 && j.topCls != j.botCls)
        return snprintf(out, (size_t)len, "TOP SIZE %d / BOTTOM SIZE %d", j.topCls, j.botCls);
    int c = j.hasTop ? j.topCls : j.botCls;
    if (c >= 0) return snprintf(out, (size_t)len, "SIZE %d (%s m)", c, k_ws[c]);
    return snprintf(out, (size_t)len, "CUSTOM %.1f m", (double)(j.hasTop ? j.topW : j.botW));
}

int part_size_badge(int def, char *out, int len) {
    PartJoints j;
    part_joints(def, &j);
    if (j.side) return snprintf(out, (size_t)len, "SIDE");
    if (j.hasTop && j.hasBot && j.topCls >= 0 && j.botCls >= 0 && j.topCls != j.botCls)
        return snprintf(out, (size_t)len, "S%d-%d", j.topCls, j.botCls);
    int c = j.hasTop ? j.topCls : j.botCls;
    if (c >= 0) return snprintf(out, (size_t)len, "S%d", c);
    return snprintf(out, (size_t)len, "S?");
}

// part_class.c - see part_class.h.
#include <math.h>
#include <stdio.h>
#include "part_class.h"
#include "part_flip.h"

static const float k_w[PSZ_COUNT] = { 0.6f, 1.2f, 2.0f, 3.0f };
static const char *const k_ws[PSZ_COUNT] = { "0.6", "1.2", "2", "3" };

float part_class_width(int cls) { return cls >= 0 && cls < PSZ_COUNT ? k_w[cls] : 0.0f; }

int part_class_of(float w) {
    for (int c = 0; c < PSZ_COUNT; c++)
        if (fabsf(w - k_w[c]) <= PSZ_TOL) return c;
    return -1;
}

void part_joints(int def, PartJoints *j) {
    const PartDef *d;
    if (def < 0 || def >= P_COUNT) {   // a bad id from outside: no joints at all, never a read past g_parts
        j->side = j->hasTop = j->hasBot = 0;
        j->topW = j->botW = 0.0f;
        j->topCls = j->botCls = -1;
        return;
    }
    d = &g_parts[def];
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
    if (def < 0 || def >= P_COUNT) return PSZ_COUNT - 1;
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
    if (p && part_vflip(p)) {   // upside down: the top joint is the bottom one
        float w = j.topW;
        int c = j.topCls;
        j.topW = j.botW; j.topCls = j.botCls;
        j.botW = w; j.botCls = c;
    }
    if (j.side) return snprintf(out, (size_t)len, "SIDE MOUNT");
    if (p && (p->sizeW > 0.0f || p->sizeH > 0.0f) && part_resizable(def)) {   // resized: its width x length
        int c = part_class_of(part_w(p));
        if (c >= 0) return snprintf(out, (size_t)len, "SIZE %d (%s x %.1f m)", c, k_ws[c], (double)part_h(p));
        return snprintf(out, (size_t)len, "%.1f x %.1f m", (double)part_w(p), (double)part_h(p));
    }
    if (j.hasTop && j.hasBot && j.topCls >= 0 && j.botCls >= 0 && j.topCls != j.botCls)
        return snprintf(out, (size_t)len, "TOP SIZE %d / BOTTOM SIZE %d", j.topCls, j.botCls);
    int c = j.hasTop ? j.topCls : j.botCls;
    if (c >= 0) return snprintf(out, (size_t)len, "(%s METERS)", k_ws[c]);
    return snprintf(out, (size_t)len, "CUSTOM %.1f m", (double)(j.hasTop ? j.topW : j.botW));
}

const char *part_type_name(int def) {
    const PartDef *d;
    if (def < 0 || def >= P_COUNT) return "PART";
    d = &g_parts[def];
    switch (d->kind) {
    case PK_POD: return "COMMAND POD";
    case PK_PROBE: return "PROBE CORE";
    case PK_TANK: return "FUEL TANK";
    case PK_ENGINE: return d->ion ? "ION ENGINE" : d->jetMach > 0.0f ? "JET ENGINE" : "ENGINE";
    case PK_SRB: return "SOLID BOOSTER";
    case PK_DECOUPLER: return "DECOUPLER";
    case PK_SIDESEP: return "SIDE DECOUPLER";
    case PK_ADAPTER: return "ADAPTER";
    case PK_NOSE: return "NOSE CONE";
    case PK_FIN: return "FIN";
    case PK_FAIRING: return "FAIRING BASE";
    case PK_CHUTE: return "PARACHUTE";
    case PK_HEATSHIELD: return "HEAT SHIELD";
    case PK_LEGS: return "LANDING LEGS";
    case PK_ASTRONAUT: return "ASTRONAUT";
    case PK_SOLAR: return "SOLAR PANEL";
    case PK_BATTERY: return "BATTERY";
    case PK_FUELCELL: return "FUEL CELL";
    case PK_GENERATOR: return "GENERATOR";
    case PK_RCS: return "RCS THRUSTER";
    case PK_MONOTANK: return "MONO TANK";
    case PK_DRILL: return "ORE DRILL";
    case PK_ORETANK: return "ORE TANK";
    case PK_CONVERTER: return "ORE REFINERY";
    case PK_LIGHT: return "LIGHT";
    case PK_LADDER: return "LADDER";
    case PK_FLAG: return "FLAG";
    case PK_SHELL: return "FAIRING HALF";
    case PK_FUELLINE: return "FUEL LINE";
    case PK_GASTANK: return "GAS TANK";
    case PK_WING: return d->gimbal > 0.0f ? "CONTROL SURFACE" : "WING";
    case PK_DOCK: return "DOCKING PORT";
    case PK_ANTENNA: return "ANTENNA";
    case PK_WHEEL: return "WHEEL";
    case PK_RADIATOR: return "RADIATOR";
    default: return "PART";
    }
}

int part_size_badge(int def, char *out, int len) {
    PartJoints j;
    part_joints(def, &j);
    if (j.side) return snprintf(out, (size_t)len, "SIDE");
    if (def >= 0 && def < P_COUNT && g_parts[def].kind == PK_POD && j.botCls >= 0)   // a pod: the size it sits on, not its nose
        return snprintf(out, (size_t)len, "S%d", j.botCls);
    if (j.hasTop && j.hasBot && j.topCls >= 0 && j.botCls >= 0 && j.topCls != j.botCls)
        return snprintf(out, (size_t)len, "S%d-%d", j.topCls, j.botCls);
    int c = j.hasTop ? j.topCls : j.botCls;
    if (c >= 0) return snprintf(out, (size_t)len, "S%d", c);
    return snprintf(out, (size_t)len, "S?");
}

// parts.c - the part catalogue. All names and numbers are original to Skytiller.
// Tuned for the 1/20 scale solar system (Earth radius ~318 km, low orbit ~1.7 km/s).
// Tanks hold 250 kg of propellant per cubic metre-ish (w*w*h) with dry = fuel/5.
// Power (EC = electric charge): pods/probe hold a small battery and their reaction wheel
// draws ecRate while turning; a Sun Tile makes 0.35 EC/s, an Isotope Core 0.75 EC/s.
#include "parts.h"

#define TANKF(w, h) ((w) * (w) * (h) * 250.0f)
#define TANK(id, nm, sp, ww, hh)                                                   \
    [id] = { .name = nm, .desc = "Liquid propellant tank", .sprite = sp,           \
             .kind = PK_TANK, .cat = CAT_FUEL, .w = ww, .h = hh, .topW = ww,        \
             .botW = ww, .dryMass = TANKF(ww, hh) / 5.0f, .fuelMax = TANKF(ww, hh), \
             .cd = 0.8f, .maxTemp = 1200.0f, .crashTol = 6.0f,                      \
             .nodes = NODE_TOP | NODE_BOTTOM | NODE_SURFACE }

// Radial (side-mounted) and stack part geometry for the 2026-12-01 parts.
#define RADIAL(ww, hh) .w = ww, .h = hh, .topW = ww, .botW = ww, .nodes = NODE_RADIAL
#define STACK(ww, hh) .w = ww, .h = hh, .topW = ww, .botW = ww, \
                      .nodes = NODE_TOP | NODE_BOTTOM | NODE_SURFACE

const PartDef g_parts[P_COUNT] = {
#include "parts_rows_a.inc"
#include "parts_rows_b.inc"
};

const char *part_cat_name(PartCat c) {
    static const char *names[CAT_COUNT] = { "COMMAND", "FUEL", "ENGINES", "COUPLING",
                                            "AERO", "UTILITY", "POWER", "MINING", "FLAME", "ROVER", "LEGACY" };
    return ((unsigned)c < (unsigned)CAT_COUNT) ? names[c] : "?";
}

int part_buildable(int id) {
    return id >= 0 && id < (int)P_COUNT && g_parts[id].kind != PK_ASTRONAUT;
}

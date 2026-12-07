// launchsite.c - see launchsite.h.
#include "sim/launchsite.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

static const char *const s_names[LAUNCHSITE_COUNT] = { "PAD 1", "PAD 2", "PAD 3", "JOINT PAD" };
static const int s_cap[LAUNCHSITE_COUNT] = { 1, 1, 1, 2 };
static const int s_first[LAUNCHSITE_COUNT] = { 0, 1, 2, 3 };   // berth of slot 0

int launchsite_valid(int site) { return site >= 1 && site <= LAUNCHSITE_COUNT; }

int launchsite_capacity(int site) { return launchsite_valid(site) ? s_cap[site - 1] : 0; }

const char *launchsite_name(int site) { return launchsite_valid(site) ? s_names[site - 1] : ""; }

int launchsite_slot_valid(int site, int slot) { return slot >= 0 && slot < launchsite_capacity(site); }

int launchsite_berth(int site, int slot) {
    return launchsite_slot_valid(site, slot) ? s_first[site - 1] + slot : -1;
}

int launchsite_berth_site(int berth, int *slot) {
    int s;
    for (s = 1; s <= LAUNCHSITE_COUNT; s++) {
        int k = berth - s_first[s - 1];
        if (k >= 0 && k < s_cap[s - 1]) {
            if (slot) *slot = k;
            return s;
        }
    }
    return 0;
}

double launchsite_pad_x(int site, int slot) {
    int b = launchsite_berth(site, slot);
    return b < 0 ? 0.0 : LAUNCHSITE_PITCH * (double)b;
}

double launchsite_angle(int site, int slot) {
    return TERRAIN_PAD_ANGLE + launchsite_pad_x(site, slot) / g_bodies[BODY_EARTH].radius;
}

double launchsite_flat_end(void) { return LAUNCHSITE_PITCH * (double)(LAUNCHSITE_BERTHS - 1) + LAUNCHSITE_FLAT_PAST; }

int launchsite_clamp(int site) { return launchsite_valid(site) ? site : LAUNCHSITE_DEFAULT; }

void launchsite_set_ground(const World *w, int online) {
    if (w->site || online) {
        if (!terrain_sites()) terrain_set_sites(1);
    } else {
        int want = w->pad ? TERRAIN_MAX_PADS : 1;
        if (terrain_sites() || terrain_pads() != want) terrain_set_pads(want);
    }
}

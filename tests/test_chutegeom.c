// test_chutegeom.c - several open parachutes fan out evenly and never cross over.
#include <math.h>
#include <string.h>
#include "t.h"
#include "sim/parts.h"
#include "render/chute_geom.c"

static Craft s_c;

static void chutes(int n) {
    memset(&s_c, 0, sizeof s_c);
    s_c.nparts = n + 1;
    s_c.parts[0].def = P_POD1;
    for (int i = 0; i < n; i++) {
        Part *p = &s_c.parts[n - i];          // part order is not left-to-right order
        p->def = P_CHUTE_RADIAL;
        p->x = -2.0f + (float)i;
        p->state = PS_ACTIVE;
    }
}

TEST(lean_one_is_straight) {
    chutes(1);
    CHECK(chute_lean(&s_c, &s_c.parts[1], 1.0f) == 0.0f);
    CHECK(chute_lean(&s_c, &s_c.parts[0], 1.0f) == 0.0f);   // not a chute
}

TEST(lean_fans_out) {
    for (int n = 2; n <= 8; n++) {
        float sum = 0.0f, prev = 9.0f;
        chutes(n);
        for (int i = 0; i < n; i++) {         // left to right
            float a = chute_lean(&s_c, &s_c.parts[n - i], 1.0f);
            CHECK(a < prev - 0.05f);          // each one further right than the last
            CHECK(fabsf(a) <= CHUTE_FAN + 1e-5f && (prev > 5.0f || prev - a <= CHUTE_LEAN + 1e-5f));
            CHECK(chute_lean(&s_c, &s_c.parts[n - i], -1.0f) == -a);
            sum += a;
            prev = a;
        }
        CHECK(fabsf(sum) < 1e-4f);            // balanced
        CHECK(chute_lean(&s_c, &s_c.parts[n], 1.0f) > 0.0f);   // leftmost leans left
    }
}

TEST(lean_ignores_packed_and_torn) {
    chutes(3);
    s_c.parts[1].state = 0;                   // rightmost still packed
    CHECK(chute_lean(&s_c, &s_c.parts[1], 1.0f) == 0.0f);
    CHECK(fabsf(chute_lean(&s_c, &s_c.parts[3], 1.0f) + chute_lean(&s_c, &s_c.parts[2], 1.0f)) < 1e-5f);
    s_c.parts[2].state |= PS_DESTROYED;       // middle one torn off: the last hangs straight
    CHECK(chute_lean(&s_c, &s_c.parts[3], 1.0f) == 0.0f);
}

TEST(lean_same_line) {
    chutes(2);
    s_c.parts[1].x = s_c.parts[2].x = 0.0f;
    CHECK(chute_lean(&s_c, &s_c.parts[1], 1.0f) == -chute_lean(&s_c, &s_c.parts[2], 1.0f));
    CHECK(chute_lean(&s_c, &s_c.parts[1], 1.0f) != 0.0f);
}

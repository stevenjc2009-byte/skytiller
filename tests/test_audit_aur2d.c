// test_audit_aur2d.c - GPU command buffer guard (limit_cmd_room), the pure half of draw_reserve's
// command-buffer check (source/gfx/draw.c). A full buffer is a hard crash on the device.
#include "t.h"
#include "core/limits.h"

#define AUR2D_BUF_WORDS 65536u   // C3D_DEFAULT_CMDBUF_SIZE 0x40000 bytes / 4
#define AUR2D_MARGIN LIM_CMD_MARGIN   // what draw.c uses
#define AUR2D_UI_KEEP LIM_CMD_UI_KEEP

TEST(aur2d_cmd_room_plenty_and_edges) {
    CHECK(limit_cmd_room(0u, AUR2D_BUF_WORDS, AUR2D_MARGIN));
    CHECK(limit_cmd_room(AUR2D_BUF_WORDS - AUR2D_MARGIN - 1u, AUR2D_BUF_WORDS, AUR2D_MARGIN));
    CHECK(!limit_cmd_room(AUR2D_BUF_WORDS - AUR2D_MARGIN, AUR2D_BUF_WORDS, AUR2D_MARGIN));
    CHECK(!limit_cmd_room(AUR2D_BUF_WORDS, AUR2D_BUF_WORDS, AUR2D_MARGIN));
}

TEST(aur2d_cmd_room_never_wraps) {
    CHECK(!limit_cmd_room(AUR2D_BUF_WORDS + 1u, AUR2D_BUF_WORDS, 0u));   // used past size: no unsigned wrap to "plenty"
    CHECK(!limit_cmd_room(0u, 0u, AUR2D_MARGIN));                        // outside a frame (size 0): refuse
    CHECK(!limit_cmd_room(0u, AUR2D_MARGIN, AUR2D_MARGIN));
}

TEST(aur2d_cmd_room_ui_keep_stops_the_world_earlier) {
    unsigned used = AUR2D_BUF_WORDS - AUR2D_MARGIN - 100u;   // 100 words above the hard margin
    CHECK(limit_cmd_room(used, AUR2D_BUF_WORDS, AUR2D_MARGIN));                    // panels may still draw
    CHECK(!limit_cmd_room(used, AUR2D_BUF_WORDS, AUR2D_MARGIN + AUR2D_UI_KEEP));   // the world under a keep may not
}

// A frame of flushes that each cost more than a typical 40-70 words never gets past size - margin.
TEST(aur2d_cmd_room_flush_storm_stops_with_margin_left) {
    unsigned cost[3] = { 45u, 70u, 300u };
    for (int k = 0; k < 3; k++) {
        unsigned used = 0, queued = 0;
        while (limit_cmd_room(used, AUR2D_BUF_WORDS, AUR2D_MARGIN + AUR2D_UI_KEEP)) {
            used += cost[k];
            queued++;
            CHECK(queued < 100000u);
            if (queued >= 100000u) break;
        }
        CHECK(used <= AUR2D_BUF_WORDS - AUR2D_MARGIN - AUR2D_UI_KEEP + cost[k]);
        CHECK(AUR2D_BUF_WORDS - used >= AUR2D_MARGIN);   // the world stopped; clip / frame end still fit
        CHECK(queued > 100u);                            // and an ordinary frame (hundreds of flushes) is untouched
    }
}

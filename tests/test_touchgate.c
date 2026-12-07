// test_touchgate.c - nothing behind an open builder dialog reacts: a control under a dialog layer
// is drawn with the touch gate on (ui_touching() = false, so no pressed fill), the dialog's own
// controls with it off. The draw wiring itself (ui.c, builder_bot.c) is 3DS-only; this pins the rule.
#include "t.h"
#include "core/touchgate.h"

TEST(touchgate_nothing_open_covers_nothing) {
    for (int l = TG_BASE; l <= TG_QR; l++) CHECK(!touchgate_covered(0u, l));
}

TEST(touchgate_menu_covers_the_builder_not_itself) {
    unsigned open = TG_OPEN(TG_MODAL);   // the 3-line menu (or save / load / clear) is up
    CHECK(touchgate_covered(open, TG_BASE));   // GO, UNDO, picker tabs, zoom, paint ...
    CHECK(!touchgate_covered(open, TG_MODAL));  // the menu's own rows keep their press
}

TEST(touchgate_each_layer_covers_only_those_below) {
    for (int top = TG_MODAL; top <= TG_QR; top++) {
        unsigned open = TG_OPEN(top);
        for (int l = TG_BASE; l <= TG_QR; l++)
            CHECK_MSG(touchgate_covered(open, l) == (l < top), "top %d layer %d", top, l);
    }
    unsigned both = TG_OPEN(TG_MODAL) | TG_OPEN(TG_CONFIRM);   // "replace flight?" over the menu
    CHECK(touchgate_covered(both, TG_BASE) && touchgate_covered(both, TG_MODAL));
    CHECK(!touchgate_covered(both, TG_CONFIRM) && !touchgate_covered(both, TG_QR));
}

TEST(touchgate_flag_follows_the_layer_being_drawn) {
    unsigned open = TG_OPEN(TG_MODAL);
    touchgate_for(open, TG_BASE);
    CHECK(touchgate_on());
    touchgate_for(open, TG_MODAL);
    CHECK(!touchgate_on());
    touchgate_set(1);
    CHECK(touchgate_on());
    touchgate_for(0u, TG_BASE);   // closed again: the builder's buttons light up as before
    CHECK(!touchgate_on());
    touchgate_set(0);
}

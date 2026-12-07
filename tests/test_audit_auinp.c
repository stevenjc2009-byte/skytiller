// test_audit_auinp.c - input handling audit checks (agent -auinp).
#include <string.h>
#include "t.h"
#include "game/input_act.h"
#include "game/mapview_touch.h"
#include "net/ngcfg.h"

#define K_A 1u
#define K_B 2u
#define K_X 1024u

// Choosing RESUME with A leaves A down: the ship must not read it (astronaut jet = A held).
TEST(auinp_resume_with_A_masks_the_held_key) {
    unsigned mask = 0, held = K_A;                       // pause opened with nothing held, A pressed on RESUME
    mask = ia_mask_after_menu(mask, held, 1);            // the menu closes
    CHECK_MSG((mvg_ship_keys(0, held, mask) & K_A) == 0, "A still reaches the ship after the menu closed");
    held = 0;                                            // A let go: the mask is dropped (flight.c: heldMask &= held)
    mask &= held;
    held = K_A;
    CHECK((mvg_ship_keys(0, held, mask) & K_A) != 0);    // a fresh A press counts again
}

TEST(auinp_menu_still_up_keeps_the_mask) {
    CHECK(ia_mask_after_menu(K_X, K_A | K_B, 0) == K_X);
    CHECK(ia_mask_after_menu(K_X, K_A | K_B, 1) == (K_A | K_B));
}

// The name typed on the keyboard cleans to nothing when it has no ASCII: that must not wipe the old name.
TEST(auinp_unprintable_name_is_not_kept) {
    char t[32];
    t[0] = (char)0xC3; t[1] = (char)0xA9; t[2] = 0;      // UTF-8 e-acute
    int n = ngcfg_clean_name(t, sizeof t);
    CHECK(n == 0);
    CHECK(!ia_text_keep(t, 0));                          // a name may not be empty: counts as CANCEL
    CHECK(ia_text_keep(t, 1));                           // a field that may be empty keeps it
    strcpy(t, "PILOT");
    ngcfg_clean_name(t, sizeof t);
    CHECK(ia_text_keep(t, 0));
}

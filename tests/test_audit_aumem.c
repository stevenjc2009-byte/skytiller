// test_audit_aumem.c - memory budget guard for the old 3DS (tag -aumem).
// Host sizeof == ARM sizeof for these structs (no pointers; World/Craft/GameState measured against
// the release ELF 2026-12-07: g_game = 0x3c0b8 = 245944). World is malloc'd whole by worldsave_load_buf,
// savename_rewrite, savethumb_make and npl_begin, and Craft sits on the stack in worldsave_load_buf and
// game_launch (the main thread has 256 KB, tools/skytiller.rsf), so growth here is felt everywhere.
#include "t.h"
#include "game/game.h"
#include "sim/craft.h"
#include "sim/world.h"

#ifndef AUMEM_WORLD_MAX
#define AUMEM_WORLD_MAX (256u * 1024u)
#endif
#ifndef AUMEM_CRAFT_MAX
#define AUMEM_CRAFT_MAX (12u * 1024u)
#endif
#ifndef AUMEM_GAME_MAX
#define AUMEM_GAME_MAX (288u * 1024u)
#endif

TEST(aumem_struct_budget) {
    CHECK_MSG(sizeof(World) <= AUMEM_WORLD_MAX, "World is %lu bytes, budget %lu", (unsigned long)sizeof(World), (unsigned long)AUMEM_WORLD_MAX);
    CHECK_MSG(sizeof(Craft) <= AUMEM_CRAFT_MAX, "Craft is %lu bytes, budget %lu", (unsigned long)sizeof(Craft), (unsigned long)AUMEM_CRAFT_MAX);
    CHECK_MSG(sizeof(GameState) <= AUMEM_GAME_MAX, "GameState is %lu bytes, budget %lu", (unsigned long)sizeof(GameState),
              (unsigned long)AUMEM_GAME_MAX);
    // a transient World plus the live one (world load, session stash) must stay a small slice of the 64 MB mode
    CHECK(2u * sizeof(World) + sizeof(GameState) < 1024u * 1024u);
}

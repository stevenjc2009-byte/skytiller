// hud_layout.h - rectangles of the top-screen flight HUD (400 x 240), shared by hud.c and
// the layout test (tests/test_hud_layout.c). Panels sit in the two side columns; the gap
// between them (x 123..262) holds the fps box, the event messages and the warnings.
#ifndef SKY_HUD_LAYOUT_H
#define SKY_HUD_LAYOUT_H

#define HUD_PAD 5                       // text inset inside a panel
// left column (x 3..123)
#define HUD_LX 3
#define HUD_LW 120
#define HUD_ALT_Y 3
#define HUD_ALT_H 56                    // ALTITUDE + SPEED, big numbers
#define HUD_RDV_Y 63
#define HUD_RDV_H 34                    // docking readout, 3 rows
#define HUD_RDV_NAME_CH 11              // target name: "TARGET" + gap + 11 glyphs fit the panel
#define HUD_AP_X 3                      // autopilot status (two lines of 21 letters), below the docking readout
#define HUD_AP_Y 100
#define HUD_AP_W 138
#define HUD_AP_H 36
#define MAP_AP_Y 64                     // same panel on the map's top screen (no docking readout there)
#define HUD_THR_Y 215
#define HUD_THR_H 22
// right column (x 262..397)
#define HUD_RX 262
#define HUD_RW 135
#define HUD_CRAFT_Y 3
#define HUD_CRAFT_H 28                  // rockets: G / RCS / HEAT row + heat bar
#define HUD_EVA_H 38
#define HUD_ORB_Y 191                   // flying: 4 rows
#define HUD_ORB_H 46
#define HUD_LAND_Y 217                  // landed: one line
#define HUD_LAND_H 20
// attitude dial, bottom centre
#define HUD_DIAL_CX 200
#define HUD_DIAL_CY 208
#define HUD_DIAL_R 17
#define HUD_DIAL_X 175
#define HUD_DIAL_Y 187
#define HUD_DIAL_W 50
#define HUD_DIAL_H 50                   // ball + the NOSE line under it; ends at 237
// angle of attack (craft with wings, in the air), left of the dial
#define HUD_AOA_X 127
#define HUD_AOA_Y 215
#define HUD_AOA_W 46
#define HUD_AOA_H 22
// centre gap
#define HUD_GAP_X 123
#define HUD_GAP_W 139
#define HUD_MSG_CX 192                  // centre of the gap
#define MAP_MSG_CX 200                  // same on the map's top screen (its gap is x 136..264)
#define HUD_MSG_W 120                   // event message text wraps at this width
#define HUD_WARN_Y 178                  // LOW POWER / NO POWER line (above the dial)
#define HUD_ROW 10                      // row pitch of the small-font panels

// other player (multiplayer, nethud.c): its line sits in the right column between the craft and orbit panels
#define HUD_NET_X 262
#define HUD_NET_Y 61
#define HUD_NET_W 135
#define HUD_NET_MAXH 66                 // 6 rows of HUD_ROW + padding; the orbit panel starts at 191
#define HUD_RACE_X 262                  // multiplayer race, two rows, below the other player's line
#define HUD_RACE_Y 130
#define HUD_RACE_W 135
#define HUD_RACE_H 26
#define MAP_NET_X 264                   // same, two rows, on the map's top screen
#define MAP_NET_Y 84
#define MAP_NET_W 132
#define MAP_NET_H 21

// Bottom-screen gauge panel (hud_gauges.c, hud_bottom.c R_GAUGES): 272 x 42, positions inside it.
// Row 1: four columns STAGE | FUEL | MONO | ORE-or-GAS. Row 2: POWER (left half) | HEAT (right half,
// starts under MONO and ends under the last column).
#define HUDG_PANEL_W 272
#define HUDG_PANEL_H 42
#define HUDG_PAD 4
#define HUDG_GAUGE_H 15                 // label line 10 + bar 5
#define HUDG_ROW1_Y 4
#define HUDG_ROW2_Y 23
#define HUDG_COL_W 62
#define HUDG_COL_PITCH 66
#define HUDG_COL_X(i) (HUDG_PAD + (i) * HUDG_COL_PITCH)
#define HUDG_HALF_W 128
#define HUDG_POWER_X HUDG_COL_X(0)
#define HUDG_HEAT_X HUDG_COL_X(2)

#endif

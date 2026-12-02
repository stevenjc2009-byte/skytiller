// test_camera.c - world<->screen mapping, view rotation, sprite rotation sign.
#include "t.h"
#include "../source/render/camera.h"

TEST(camera_roundtrip_far_from_origin) {
    Camera c; camera_init(&c, 200.0f, 120.0f);
    c.pos = v2d(1.496e11, -3.0e7); c.scale = 3.0f; c.rot = 0.7f;
    Vec2d w = v2d(1.496e11 + 12.5, -3.0e7 - 40.25);
    Vec2f s = camera_to_screen(&c, w);
    Vec2d back = camera_to_world(&c, s.x, s.y);
    CHECK_NEAR(back.x, w.x, 0.01);
    CHECK_NEAR(back.y, w.y, 0.01);
}

TEST(camera_up_rot_puts_radial_up) {
    Camera c; camera_init(&c, 200.0f, 120.0f);
    Vec2d centre = v2d(1000.0, 2000.0);
    double angs[] = { 0.0, 1.0, 2.5, -2.0, 3.1 };
    for (int i = 0; i < 5; i++) {
        Vec2d up = v2d(cos(angs[i]), sin(angs[i]));
        c.pos = v2d_add(centre, v2d_scale(up, 600000.0));
        c.rot = camera_up_rot(centre, c.pos);
        Vec2f s = camera_to_screen(&c, v2d_add(c.pos, v2d_scale(up, 5.0)));  // 5 m further out
        CHECK_NEAR(s.x, 200.0, 0.05);
        CHECK(s.y < 120.0f - 70.0f);              // above the centre on screen
    }
}

TEST(camera_sprite_rot_direction) {
    // World rot +90 deg (CCW) with a level view: nose points world -x = screen left,
    // which is a counter-clockwise turn = negative draw_sprite rotation.
    Camera c; camera_init(&c, 200.0f, 120.0f);
    CHECK_NEAR(camera_sprite_rot(&c, SKY_PI / 2), -SKY_PI / 2, 1e-6);
    Vec2d nose = v2d_rot(v2d(0.0, 1.0), SKY_PI / 2);
    Vec2f s = camera_to_screen(&c, nose);
    CHECK(s.x < 200.0f);
}

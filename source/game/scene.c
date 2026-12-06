// scene.c - see scene.h
#include "scene.h"

#include <string.h>

#include "../core/uiopt.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../platform/timing.h"

#define MAX_SCENES 32

static const Scene *s_reg[MAX_SCENES];
static int s_nreg;
static const Scene *s_cur, *s_pending;
static void *s_pending_arg;
static bool s_has_pending;

void scene_register(const Scene *s)
{
    if (!s || !s->name) return;
    for (int i = 0; i < s_nreg; i++)
        if (s_reg[i] == s || strcmp(s_reg[i]->name, s->name) == 0) return;
    if (s_nreg < MAX_SCENES) s_reg[s_nreg++] = s;
    else log_printf("scene: registry full, %s dropped", s->name);
}

const Scene *scene_find(const char *name)
{
    for (int i = 0; name && i < s_nreg; i++)
        if (strcmp(s_reg[i]->name, name) == 0) return s_reg[i];
    return NULL;
}

void scene_set(const Scene *s, void *arg)
{
    s_pending = s;
    s_pending_arg = arg;
    s_has_pending = true;
}

bool scene_set_by_name(const char *name, void *arg)
{
    const Scene *s = scene_find(name);
    if (!s) return false;
    scene_set(s, arg);
    return true;
}

const Scene *scene_current(void) { return s_cur; }
bool scene_change_pending(void) { return s_has_pending; }

void scene_apply_pending(void)
{
    if (!s_has_pending) return;
    s_has_pending = false;
    if (s_cur && s_cur->leave) s_cur->leave();
    s_cur = s_pending;
    log_printf("scene: -> %s", s_cur && s_cur->name ? s_cur->name : "(none)");
    if (s_cur && s_cur->enter) s_cur->enter(s_pending_arg);
    timing_reset_window();   // loading frames must not force 30 fps
    timing_skip_interval();  // ...nor run the next frame as 4 catch-up sim steps
}

void scene_update(float dt)
{
    if (s_cur && s_cur->update) s_cur->update(dt);
}

// Bigger text is asked for here; a screen or panel with no room for it turns it off for itself,
// and nothing drawn after the scene inherits it.
static void draw_screen(void (*draw)(void))
{
    if (!draw) return;
    font_set_tall(uiopt_big());
    draw();
    font_set_tall(false);
}

void scene_draw_top(void) { draw_screen(s_cur ? s_cur->draw_top : NULL); }
void scene_draw_bottom(void) { draw_screen(s_cur ? s_cur->draw_bottom : NULL); }

// scene.h - scene system. One scene is current; scene_set() is deferred and
// applied by main at the end of the frame (old->leave, new->enter(arg)).
// Every callback may be NULL. update() runs once per fixed 1/60 s step
// (1..4 per frame); draw_top/draw_bottom once per frame.
#ifndef SKY_SCENE_H
#define SKY_SCENE_H

#include <stdbool.h>

typedef struct Scene {
    const char *name;
    void (*enter)(void *arg);
    void (*leave)(void);
    void (*update)(float dt);
    void (*draw_top)(void);      // 400x240, already bound
    void (*draw_bottom)(void);   // 320x240, already bound
} Scene;

// Registry so scenes can be found by name ("scene NAME" autotest command,
// title -> "menu"). Max 32 scenes.
void scene_register(const Scene *s);
const Scene *scene_find(const char *name);

void scene_set(const Scene *s, void *arg);           // deferred to frame end
bool scene_set_by_name(const char *name, void *arg); // false if not registered
const Scene *scene_current(void);
bool scene_change_pending(void);

// Called by main.c only.
void scene_apply_pending(void);
void scene_update(float dt);
void scene_draw_top(void);
void scene_draw_bottom(void);

// Defined by game.c: registers every scene and initialises the game state.
void game_register_scenes(void);

extern const Scene scene_title;

#endif

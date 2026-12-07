// part_class.h - part size classes (2026-12-02): the joint widths the game uses (0.6, 1.2, 2, 3 m)
// as SIZE 0..3, worked out from each part's topW / botW / nodes, never typed by hand.
#ifndef SKY_PART_CLASS_H
#define SKY_PART_CLASS_H

#include "craft.h"

#define PSZ_COUNT 4          // size classes 0..3
#define PSZ_SIDE PSZ_COUNT   // sort rank of side-mounted parts (after every stack class)
#define PSZ_TOL 0.05f        // a joint width this close to a class width belongs to it

float part_class_width(int cls);          // 0.6, 1.2, 2.0, 3.0 m
int part_class_of(float w);               // class whose width is within PSZ_TOL of w, else -1

// The stack joints of a catalogue part. Side-mounted parts (radial, fairing shell halves) have
// none. An engine's lower end is a nozzle, not a joint, so engines only have a top joint.
typedef struct {
    int side;                // side mounted
    int hasTop, hasBot;      // joint present
    float topW, botW;        // joint widths (m), valid when present
    int topCls, botCls;      // class, -1 = on none of the four
} PartJoints;
void part_joints(int def, PartJoints *j);

// Size line for the part card: "(1.2 METERS)", "TOP SIZE 0 / BOTTOM SIZE 1", "SIDE MOUNT"; a
// resized tank or fairing half (p != NULL) shows its width and length: "SIZE 2 (2 x 5.5 m)", "1.7 x 4.2 m".
// Returns the text length.
int part_size_label(int def, const Part *p, char *out, int len);
// The part's type for the card's orange line: "FUEL TANK", "COMMAND POD", "ENGINE"...
const char *part_type_name(int def);
// Short tag for a part-list row: "S1", "S1-2" (top-bottom, adapters), "SIDE"; a pod shows the size it sits on.
int part_size_badge(int def, char *out, int len);
// Sort rank for the part list: 0..3 the part's main class, PSZ_SIDE for side mounts.
int part_size_rank(int def);

#endif

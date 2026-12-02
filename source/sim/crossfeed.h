// crossfeed.h - fuel lines (asparagus staging). Host-compilable.
//
// PLACEMENT RULE: a Fuel Line (PK_FUELLINE) is a radial part. It sits on the side surface of the
// DONOR tank (its parent, e.g. a booster) and points outward (ATT_SIDE_L / R). It carries fuel from
// the donor's fuel group to the group of the first tank its tip reaches along the line's own height
// (within FEED_REACH of the tip): the RECEIVER (e.g. the core). Put it on a booster's inner side,
// beside the side clamp, with its tip against the core. Flow is one way: donor -> receiver.
//
// FLOW RULE: an engine drains its own fuel group's donors first (the donor's own engines get
// their share before the receiver takes the leftover), then its own tanks. Chains work
// (outer booster -> inner booster -> core): the farthest donor drains first. Every group is drained
// proportionally across its tanks, as before. Without lines everything behaves as before.
#ifndef SKY_CROSSFEED_H
#define SKY_CROSSFEED_H

#include "craft.h"

#define FEED_REACH 0.5f        // m a line's tip may be from the tank it feeds
#define FEED_MAX_EDGES 32

typedef struct { int from, to; } FeedEdge;   // fuel group labels (sim_label mode 1 roots)

// The feed links of craft c (lab = sim_label(c, lab, 1)). Returns how many (<= max).
int sim_feed_edges(const Craft *c, const int *lab, FeedEdge *e, int max);
// The groups that can supply `group`, in drain order: farthest donor first, `group` itself last.
// Returns how many written to out (<= max).
int sim_feed_sources(const FeedEdge *e, int ne, int group, int *out, int max);
// Share out one step's propellant over ng group labels (0 .. ng-1). demand[g] = kg group g's engines want, avail[g] = kg its tanks
// hold (both indexed by group label). Fills take[g] = kg drawn from group g's tanks, and
// reach[g] = kg group g's engines can get at (own tanks + donors) before this step's draws.
void sim_feed_allocate(const FeedEdge *e, int ne, int ng, const double *demand, const double *avail,
                       double *take, double *reach);
// Mark in lit[] (indexed by label) every donor group that feeds a group already marked.
void sim_feed_mark(const Craft *c, const int *lab, int *lit);

#endif

// touchgate.h - a finger held on a control that a dialog covers must not light that control up.
// The builder's bottom screen is drawn in layers (the builder, then its menu / save / load list,
// then the "replace flight?" question, then a QR view). A control is "covered" when any layer
// above it is open; while a covered layer is drawn the gate is on and ui_touching() reports no
// touch, so nothing behind an open dialog shows a pressed fill. Taps are not affected: the
// builder already skips every control of a covered layer in its update.
#ifndef SKY_TOUCHGATE_H
#define SKY_TOUCHGATE_H

enum { TG_BASE = 0, TG_MODAL, TG_CONFIRM, TG_QR };   // layers, bottom to top
#define TG_OPEN(layer) (1u << (layer))               // bit set in the `open` mask: that layer is up

// 1 when a layer above `layer` is open (TG_BASE is always open and never covers itself).
int touchgate_covered(unsigned open, int layer);

void touchgate_set(int on);                          // 1: ui_touching() reports nothing
int touchgate_on(void);
void touchgate_for(unsigned open, int layer);        // = touchgate_set(touchgate_covered(open, layer))

#endif

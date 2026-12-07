// builder_confirm.h - "REPLACE CURRENT FLIGHT?" asked before LAUNCH (builder) or LOAD
// (saves) throws away a flight that changed since it was last saved.
#ifndef SKY_BUILDER_CONFIRM_H
#define SKY_BUILDER_CONFIRM_H

// The dialog itself, shared by the builder and the saves screen (bottom screen).
void replace_confirm_draw(void);
int replace_confirm_input(void);   // +1 YES (A / tap), -1 NO (B / tap), 0 nothing yet

// Builder: bld_launch asks bld_confirm_launch first (1 = go ahead now, 0 = dialog
// opened). bld_confirm_update runs the dialog (1 = it is up: skip the builder's own
// input). bld_confirm_draw_bottom = the builder's bottom screen + the dialog.
int bld_confirm_launch(void);
int bld_confirm_update(void);
int bld_confirm_is_open(void);   // the dialog is up
void bld_confirm_draw_bottom(void);

#endif

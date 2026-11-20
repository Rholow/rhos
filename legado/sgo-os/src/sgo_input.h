/* SGO input: Linux evdev (gamepads, Joy-Con, keyboard, console buttons, touch)
 * plus a scripted source used by automated tests. */
#ifndef SGO_INPUT_H
#define SGO_INPUT_H

enum { IN_NONE, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_A, IN_B, IN_X, IN_Y, IN_L, IN_R,
       IN_START, IN_HOME, IN_TOUCH, IN_SHOT, IN_QUIT, IN_POWER, IN_TOUCH_DOWN, IN_VOLUP, IN_VOLDOWN, IN_MINUS,
       IN_ZL, IN_ZR, IN_CAPTURE, IN_L3, IN_R3, IN_COUNT };

typedef struct { int type; int x, y; char arg[64]; } InEvent;

void input_open(void);
void input_close(void);
/* Wait up to timeout_ms; returns 1 and fills *e when a press/tap happened. */
int  input_poll(InEvent *e, int timeout_ms);
unsigned input_held(void);          /* bitmask of (1 << IN_x) currently held */
void input_stick(int right, int *x, int *y);   /* analog stick position -100..100 (0 = left stick, 1 = right) */
int  input_touch(int *x, int *y);   /* 1 while a finger is down, logical coords */
int  input_device_count(void);
const char *input_device_name(int i);
const char *input_name(int type);
int  input_scripted(void);
void input_set_touch_rot(int r);    /* 0..3 forces the touch orientation, -1 = automatic */
int  input_touch_rot(int disp_rot, int fb_w, int fb_h, int t_w, int t_h);
void input_map_touch(int rot, int t_w, int t_h, int tx, int ty, int *x, int *y);
int  input_touch_raw(int *x, int *y, int *max_x, int *max_y);
#endif

#pragma once
// Types shared across the sketch (kept in a header so the Arduino builder's
// auto-generated function prototypes can see them).
#include <stdint.h>

enum Scene { SC_DARK, SC_NIGHT, SC_ALMOST, SC_WAKE, SC_SETUP };
enum UiMode { UI_SCENE, UI_CLOCK, UI_EDIT };
struct Btn { int x, y, w, h; int value; };

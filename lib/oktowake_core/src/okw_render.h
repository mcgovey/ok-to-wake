#pragma once
#include "okw_types.h"
#include "okw_app.h"

namespace okw {

// Minimal drawing surface. The board implements it over Arduino_GFX's canvas;
// the host tests implement it over a plain pixel buffer that saves PNGs.
class Canvas {
 public:
  virtual ~Canvas() {}
  virtual void fillScreen(uint16_t c) = 0;
  virtual void fillRect(int x, int y, int w, int h, uint16_t c) = 0;
  virtual void fillCircle(int x, int y, int r, uint16_t c) = 0;
  virtual void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) = 0;
  virtual void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) = 0;
  virtual void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) = 0;
  // Built-in 5x7 font scaled by `size` (each character is 6*size wide, 8*size tall)
  virtual void drawText(int x, int y, int size, uint16_t c, const char *s) = 0;
};

void render(const Frame &f, Canvas &cv);

// Panel controls the board provides.
class PanelOps {
 public:
  virtual ~PanelOps() {}
  virtual void flush() = 0;                    // push the canvas to the screen
  virtual void setBrightness(uint8_t b) = 0;
  // Not called by the Presenter: Waveshare's examples never put the panel to
  // sleep, and the library's wake order (display-on before sleep-out) is
  // unproven on this board. Dark = a black frame at brightness 0.
  virtual void setPower(bool on) = 0;
};

// Decides when to redraw and eases brightness. On the board this is the whole
// display loop, so the same code that's tested here is what runs there.
class Presenter {
 public:
  Presenter(Canvas &cv, PanelOps &ops) : cv_(cv), ops_(ops) {}
  void tick(const Frame &f, uint32_t ms);
  uint8_t brightness() const { return cur_; }
  bool powered() const { return !dark_; }   // false once the black frame is up at brightness 0
  uint32_t panelCommands = 0;                // brightness writes + flushes, for the logs
  const Frame &shown() const { return shown_; }
  uint32_t redraws = 0;

 private:
  Canvas &cv_;
  PanelOps &ops_;
  Frame shown_;
  bool first_ = true, dark_ = false;
  uint8_t cur_ = 0, target_ = 0;
  uint32_t lastFade_ = 0;
};

}  // namespace okw

#pragma once
// A plain pixel buffer that implements okw::Canvas, plus a PNG writer, so the
// firmware's real drawing code can be looked at on a computer.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "okw_render.h"

#define PROGMEM
#include "../../lib/GFX_Library_for_Arduino/src/font/glcdfont.h"
#undef PROGMEM

class SoftCanvas : public okw::Canvas {
 public:
  static constexpr int W = okw::SCREEN_W, H = okw::SCREEN_H;
  std::vector<uint16_t> px = std::vector<uint16_t>(W * H, 0);

  void set(int x, int y, uint16_t c) { if (x >= 0 && y >= 0 && x < W && y < H) px[y * W + x] = c; }
  uint16_t get(int x, int y) const { return px[y * W + x]; }

  void fillScreen(uint16_t c) override { std::fill(px.begin(), px.end(), c); }
  void fillRect(int x, int y, int w, int h, uint16_t c) override {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) set(i, j, c);
  }
  void fillCircle(int x0, int y0, int r, uint16_t c) override {
    for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) if (i * i + j * j <= r * r + r) set(x0 + i, y0 + j, c);
  }
  static bool inRR(int i, int j, int x, int y, int w, int h, int r) {
    if (i < x || j < y || i >= x + w || j >= y + h) return false;
    int cx = std::clamp(i, x + r, x + w - 1 - r), cy = std::clamp(j, y + r, y + h - 1 - r);
    int dx = i - cx, dy = j - cy;
    return dx * dx + dy * dy <= r * r + r;
  }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) override {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) if (inRR(i, j, x, y, w, h, r)) set(i, j, c);
  }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) override {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++)
      if (inRR(i, j, x, y, w, h, r) && !inRR(i, j, x + 1, y + 1, w - 2, h - 2, std::max(0, r - 1))) set(i, j, c);
  }
  void fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3, uint16_t c) override {
    int mnx = std::min({x1, x2, x3}), mxx = std::max({x1, x2, x3}), mny = std::min({y1, y2, y3}), mxy = std::max({y1, y2, y3});
    auto e = [](int ax, int ay, int bx, int by, int qx, int qy) { return (long)(bx - ax) * (qy - ay) - (long)(by - ay) * (qx - ax); };
    for (int j = mny; j <= mxy; j++) for (int i = mnx; i <= mxx; i++) {
      long a = e(x1, y1, x2, y2, i, j), b = e(x2, y2, x3, y3, i, j), d = e(x3, y3, x1, y1, i, j);
      if ((a >= 0 && b >= 0 && d >= 0) || (a <= 0 && b <= 0 && d <= 0)) set(i, j, c);
    }
  }
  void drawText(int x, int y, int size, uint16_t c, const char *s) override {
    for (; *s; s++, x += 6 * size)
      for (int i = 0; i < 5; i++) {
        uint8_t colBits = font[(uint8_t)*s * 5 + i];
        for (int b = 0; b < 8; b++) if (colBits & (1 << b)) fillRect(x + i * size, y + b * size, size, size, c);
      }
  }

  int litPixels() const { int n = 0; for (auto p : px) if (p) n++; return n; }
  // bounding box of lit pixels; returns false if none
  bool litBox(int &x0, int &y0, int &x1, int &y1) const {
    x0 = W; y0 = H; x1 = -1; y1 = -1;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (px[y * W + x]) {
      x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
    }
    return x1 >= 0;
  }
};

// ---- minimal PNG writer (stored deflate blocks, no zlib needed) -------------
namespace png {
inline uint32_t crc(const uint8_t *d, size_t n, uint32_t c = 0xFFFFFFFFu) {
  static uint32_t t[256]; static bool init = false;
  if (!init) { for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = (k & 1) ? 0xEDB88320u ^ (k >> 1) : k >> 1; t[i] = k; } init = true; }
  for (size_t i = 0; i < n; i++) c = t[(c ^ d[i]) & 0xFF] ^ (c >> 8);
  return c;
}
inline void be32(std::vector<uint8_t> &v, uint32_t x) { v.push_back(x >> 24); v.push_back(x >> 16); v.push_back(x >> 8); v.push_back(x); }
inline void chunk(FILE *f, const char *type, const std::vector<uint8_t> &data) {
  std::vector<uint8_t> b; be32(b, (uint32_t)data.size());
  std::vector<uint8_t> td(type, type + 4); td.insert(td.end(), data.begin(), data.end());
  b.insert(b.end(), td.begin(), td.end());
  be32(b, crc(td.data(), td.size()) ^ 0xFFFFFFFFu);
  fwrite(b.data(), 1, b.size(), f);
}
// rgb: w*h*3 bytes
inline bool write(const std::string &path, int w, int h, const std::vector<uint8_t> &rgb) {
  FILE *f = fopen(path.c_str(), "wb");
  if (!f) return false;
  const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ihdr; be32(ihdr, w); be32(ihdr, h);
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  chunk(f, "IHDR", ihdr);
  std::vector<uint8_t> raw;
  for (int y = 0; y < h; y++) { raw.push_back(0); raw.insert(raw.end(), rgb.begin() + y * w * 3, rgb.begin() + (y + 1) * w * 3); }
  std::vector<uint8_t> z = {0x78, 0x01};
  size_t pos = 0;
  uint32_t a = 1, b2 = 0;
  for (uint8_t v : raw) { a = (a + v) % 65521; b2 = (b2 + a) % 65521; }
  while (pos < raw.size() || raw.empty()) {
    size_t n = std::min<size_t>(65535, raw.size() - pos);
    bool last = pos + n >= raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back(n & 0xFF); z.push_back(n >> 8); z.push_back(~n & 0xFF); z.push_back((~n >> 8) & 0xFF);
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
    if (last) break;
  }
  be32(z, (b2 << 16) | a);
  chunk(f, "IDAT", z);
  chunk(f, "IEND", {});
  fclose(f);
  return true;
}
inline void toRGB(const std::vector<uint16_t> &px, std::vector<uint8_t> &out) {
  out.resize(px.size() * 3);
  for (size_t i = 0; i < px.size(); i++) {
    uint16_t p = px[i];
    out[i * 3] = ((p >> 11) & 31) * 255 / 31; out[i * 3 + 1] = ((p >> 5) & 63) * 255 / 63; out[i * 3 + 2] = (p & 31) * 255 / 31;
  }
}
}  // namespace png

// A fake panel: remembers what's actually visible (last flushed image, brightness, power).
class PanelSim : public okw::PanelOps {
 public:
  explicit PanelSim(SoftCanvas &cv) : cv_(cv) {}
  void flush() override { visible = cv_.px; flushes++; }
  void setBrightness(uint8_t b) override { brightness = b; }
  void setPower(bool on) override { power = on; }
  bool dark() const {   // nothing a person in the room could see
    if (!power || brightness == 0) return true;
    for (auto p : visible) if (p) return false;
    return true;
  }
  std::vector<uint16_t> visible = std::vector<uint16_t>(okw::SCREEN_W * okw::SCREEN_H, 0);
  uint8_t brightness = 0;
  bool power = true;
  int flushes = 0;
 private:
  SoftCanvas &cv_;
};

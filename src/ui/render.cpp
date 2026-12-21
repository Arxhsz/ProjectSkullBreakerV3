// Project Skull Breaker v3 — framebuffer renderer. See include/render.h.

#include "render.h"
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>
#include <utility>

namespace rd {
namespace {

constexpr int BAND = 8; // rows per push / per diff cell (8 x 16 px cells)

Arduino_GFX *g = nullptr;
uint16_t *back = nullptr;  // what we draw into
uint16_t *front = nullptr; // what the panel shows
uint8_t *tmp3 = nullptr;   // internal-RAM 18-bit (3 bytes/px) staging for one band

// Touched area since the last flush: [tx0, tx1) x [ty0, ty1)
int tx0 = W, ty0 = H, tx1 = 0, ty1 = 0;

// Background self-heal: which band to re-push next, and when we last did.
int healBand = 0;
uint32_t lastHealMs = 0;
constexpr uint32_t HEAL_INTERVAL_MS = 16; // ~1 full-screen heal pass per second

inline bool clipRect(int &x, int &y, int &w, int &h) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  return w > 0 && h > 0;
}

inline uint8_t cov(float v) { // coverage 0..1 -> 0..255
  if (v <= 0.f) return 0;
  if (v >= 1.f) return 255;
  return (uint8_t)(v * 255.f + 0.5f);
}

inline void plot(int x, int y, uint16_t c, uint8_t a) {
  if (a == 0 || (unsigned)x >= (unsigned)W || (unsigned)y >= (unsigned)H) return;
  uint16_t &p = back[y * W + x];
  p = blend(c, p, a);
}

void maskRaw(const uint8_t *data, int mw, int mh, int x, int y, uint16_t c, uint8_t opacity) {
  int sx = 0, sy = 0, w = mw, h = mh;
  if (x < 0) { sx = -x; w += x; x = 0; }
  if (y < 0) { sy = -y; h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w <= 0 || h <= 0) return;
  touch(x, y, w, h);
  for (int j = 0; j < h; j++) {
    const uint8_t *src = data + (sy + j) * mw + sx;
    uint16_t *dst = back + (y + j) * W + x;
    for (int i = 0; i < w; i++) {
      uint8_t a = src[i];
      if (!a) continue;
      if (opacity != 255) a = (uint8_t)((a * (opacity + 1)) >> 8);
      dst[i] = blend(c, dst[i], a);
    }
  }
}

int glyphIndex(const AAFont &f, char ch) {
  if (f.count == 95) return (ch >= 32 && ch <= 126) ? ch - 32 : -1;
  const char *p = strchr(f.charset, ch);
  return (p && ch) ? (int)(p - f.charset) : -1;
}

void pushRegion(int x, int y, int w, int h) {
  // The ILI9488 only takes 18-bit colour over SPI. The library's
  // draw16bitRGBBitmap converts on the fly with three single-byte bus writes
  // PER PIXEL (~460k calls for a full frame) -- so slow the frame visibly
  // scans down the panel. Instead pack this band into a contiguous 18-bit
  // (RGB666, 3 bytes/px) buffer once and push it in a single bulk writeBytes
  // via draw24bitRGBBitmap. Same byte layout the 16-bit path produced, so
  // colours are identical. Also update the front buffer for the next diff.
  uint8_t *p = tmp3;
  for (int j = 0; j < h; j++) {
    const uint16_t *src = back + (y + j) * W + x;
    uint16_t *dstFront = front + (y + j) * W + x;
    for (int i = 0; i < w; i++) {
      uint16_t d = src[i];
      dstFront[i] = d;
      *p++ = (d & 0xF800) >> 8; // R
      *p++ = (d & 0x07E0) >> 3; // G
      *p++ = (d & 0x001F) << 3; // B
    }
  }
  g->draw24bitRGBBitmap(x, y, tmp3, w, h);
}

} // namespace

bool begin(Arduino_GFX *gfx) {
  g = gfx;
  back = (uint16_t *)heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM);
  front = (uint16_t *)heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM);
  tmp3 = (uint8_t *)heap_caps_malloc(W * BAND * 3, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  return back && front && tmp3;
}

uint16_t *buffer() { return back; }

void touch(int x, int y, int w, int h) {
  if (!clipRect(x, y, w, h)) return;
  if (x < tx0) tx0 = x;
  if (y < ty0) ty0 = y;
  if (x + w > tx1) tx1 = x + w;
  if (y + h > ty1) ty1 = y + h;
}

void clear(uint16_t c) { fillRect(0, 0, W, H, c); }

void fillRect(int x, int y, int w, int h, uint16_t c) {
  if (!clipRect(x, y, w, h)) return;
  touch(x, y, w, h);
  for (int j = 0; j < h; j++) {
    uint16_t *p = back + (y + j) * W + x;
    for (int i = 0; i < w; i++) p[i] = c;
  }
}

void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  fillRect(x, y + r, w, h - 2 * r, c);
  fillRect(x + r, y, w - 2 * r, r, c);
  fillRect(x + r, y + h - r, w - 2 * r, r, c);
  for (int j = 0; j < r; j++) {
    for (int i = 0; i < r; i++) {
      float dx = r - (i + 0.5f), dy = r - (j + 0.5f);
      uint8_t a = cov(r + 0.5f - sqrtf(dx * dx + dy * dy));
      plot(x + i, y + j, c, a);
      plot(x + w - 1 - i, y + j, c, a);
      plot(x + i, y + h - 1 - j, c, a);
      plot(x + w - 1 - i, y + h - 1 - j, c, a);
    }
  }
  touch(x, y, w, h);
}

void strokeRoundRect(int x, int y, int w, int h, int r, int t, uint16_t c) {
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  if (r < t) r = t;
  fillRect(x + r, y, w - 2 * r, t, c);
  fillRect(x + r, y + h - t, w - 2 * r, t, c);
  fillRect(x, y + r, t, h - 2 * r, c);
  fillRect(x + w - t, y + r, t, h - 2 * r, c);
  for (int j = 0; j < r; j++) {
    for (int i = 0; i < r; i++) {
      float dx = r - (i + 0.5f), dy = r - (j + 0.5f);
      float d = sqrtf(dx * dx + dy * dy);
      float v = (r + 0.5f - d);
      v = (v > 1.f ? 1.f : v) - ((r - t + 0.5f - d) > 1.f ? 1.f : ((r - t + 0.5f - d) < 0.f ? 0.f : (r - t + 0.5f - d)));
      uint8_t a = cov(v);
      plot(x + i, y + j, c, a);
      plot(x + w - 1 - i, y + j, c, a);
      plot(x + i, y + h - 1 - j, c, a);
      plot(x + w - 1 - i, y + h - 1 - j, c, a);
    }
  }
  touch(x, y, w, h);
}

void fillCircle(float cx, float cy, float r, uint16_t c, uint8_t opacity) {
  int x0 = (int)floorf(cx - r - 1), x1 = (int)ceilf(cx + r + 1);
  int y0 = (int)floorf(cy - r - 1), y1 = (int)ceilf(cy + r + 1);
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      uint8_t a = cov(r + 0.5f - sqrtf(dx * dx + dy * dy));
      if (opacity != 255) a = (uint8_t)((a * (opacity + 1)) >> 8);
      plot(x, y, c, a);
    }
  }
  touch(x0, y0, x1 - x0, y1 - y0);
}

void arc(float cx, float cy, float r, float thick, float a0, float a1, uint16_t c, uint8_t opacity) {
  const float ht = thick * 0.5f;
  const float sx = cosf(a0), sy = sinf(a0), ex = cosf(a1), ey = sinf(a1);
  const float p0x = cx + r * sx, p0y = cy + r * sy; // cap centres
  const float p1x = cx + r * ex, p1y = cy + r * ey;
  // Bounding box from samples along the arc.
  float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
  for (int k = 0; k <= 8; k++) {
    float a = a0 + (a1 - a0) * k / 8.f;
    float px = cx + r * cosf(a), py = cy + r * sinf(a);
    bx0 = fminf(bx0, px); by0 = fminf(by0, py);
    bx1 = fmaxf(bx1, px); by1 = fmaxf(by1, py);
  }
  int x0 = (int)floorf(bx0 - ht - 2), x1 = (int)ceilf(bx1 + ht + 2);
  int y0 = (int)floorf(by0 - ht - 2), y1 = (int)ceilf(by1 + ht + 2);
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      float px = x + 0.5f - cx, py = y + 0.5f - cy;
      float dist;
      // Inside the angular sector? (span < pi)
      if (sx * py - sy * px >= 0.f && px * ey - py * ex >= 0.f) {
        dist = fabsf(sqrtf(px * px + py * py) - r);
      } else {
        float d0x = x + 0.5f - p0x, d0y = y + 0.5f - p0y;
        float d1x = x + 0.5f - p1x, d1y = y + 0.5f - p1y;
        dist = sqrtf(fminf(d0x * d0x + d0y * d0y, d1x * d1x + d1y * d1y));
      }
      uint8_t a = cov(ht + 0.5f - dist);
      if (opacity != 255) a = (uint8_t)((a * (opacity + 1)) >> 8);
      plot(x, y, c, a);
    }
  }
  touch(x0, y0, x1 - x0, y1 - y0);
}

void line(float x0, float y0, float x1, float y1, uint16_t c, uint8_t opacity, int thick) {
  for (int t = 0; t < thick; t++) {
    float ax = x0, ay = y0, bx = x1, by = y1;
    const bool steep = fabsf(by - ay) > fabsf(bx - ax);
    if (steep) { std::swap(ax, ay); std::swap(bx, by); }
    if (ax > bx) { std::swap(ax, bx); std::swap(ay, by); }
    ay += t; by += t; // second pass: offset across the line
    const float dx = bx - ax, grad = dx < 0.001f ? 0.f : (by - ay) / dx;
    const int xs = (int)lroundf(ax), xe = (int)lroundf(bx);
    float y = ay + grad * (xs - ax);
    int minX = W, minY = H, maxX = -1, maxY = -1;
    for (int x = xs; x <= xe; x++, y += grad) {
      const int yi = (int)floorf(y);
      const float f = y - yi;
      for (int k = 0; k < 2; k++) {
        const int px = steep ? yi + k : x, py = steep ? x : yi + k;
        const float cv = (k ? f : 1.f - f) * (opacity + 1) / 256.f;
        plot(px, py, c, (uint8_t)(cv * 255.f));
        if (px < minX) minX = px;
        if (px > maxX) maxX = px;
        if (py < minY) minY = py;
        if (py > maxY) maxY = py;
      }
    }
    if (maxX >= 0) touch(minX, minY, maxX - minX + 1, maxY - minY + 1);
  }
}

void mask(const AlphaMask &m, int x, int y, uint16_t c, uint8_t opacity) {
  maskRaw(m.data, m.w, m.h, x, y, c, opacity);
}

int textWidth(const AAFont &f, const char *s, int tracking) {
  int w = 0, n = 0;
  for (; *s; s++) {
    int gi = glyphIndex(f, *s);
    if (gi < 0) continue;
    w += f.glyphs[gi].advance + tracking;
    n++;
  }
  return n ? w - tracking : 0;
}

int text(const AAFont &f, int x, int y, const char *s, uint16_t c, int tracking) {
  int base = y + f.ascent;
  for (; *s; s++) {
    int gi = glyphIndex(f, *s);
    if (gi < 0) continue;
    const GlyphInfo &gl = f.glyphs[gi];
    if (gl.w && gl.h) maskRaw(f.bitmap + gl.offset, gl.w, gl.h, x + gl.xOff, base + gl.yOff, c, 255);
    x += gl.advance + tracking;
  }
  return x;
}

void textCentered(const AAFont &f, int cx, int y, const char *s, uint16_t c, int tracking) {
  text(f, cx - textWidth(f, s, tracking) / 2, y, s, c, tracking);
}

void textRight(const AAFont &f, int rightX, int y, const char *s, uint16_t c) {
  text(f, rightX - textWidth(f, s), y, s, c);
}

void flush() {
  if (!g || tx0 >= tx1 || ty0 >= ty1) return;
  // Per BAND-row band, find which 16-px column chunks changed and push each
  // run of changed chunks on its own. Scattered changes (stars, glyphs)
  // then cost only their own pixels instead of a full-width strip.
  constexpr int CHUNK = 16, NCHUNK = W / CHUNK; // 20 chunks -> fits a uint32
  const int c0 = tx0 / CHUNK, c1 = (tx1 + CHUNK - 1) / CHUNK;
  for (int by = ty0; by < ty1; by += BAND) {
    const int bh = (by + BAND <= ty1) ? BAND : ty1 - by;
    uint32_t dirty = 0;
    for (int y = by; y < by + bh; y++) {
      const uint32_t *b32 = (const uint32_t *)(back + y * W);
      const uint32_t *f32 = (const uint32_t *)(front + y * W);
      for (int c = c0; c < c1; c++) {
        if (dirty & (1u << c)) continue;
        const int i0 = c * (CHUNK / 2);
        for (int i = i0; i < i0 + CHUNK / 2; i++)
          if (b32[i] != f32[i]) { dirty |= 1u << c; break; }
      }
    }
    for (int c = c0; c < c1;) {
      if (!(dirty & (1u << c))) { c++; continue; }
      int e = c;
      while (e + 1 < NCHUNK && (dirty & (1u << (e + 1)))) e++;
      pushRegion(c * CHUNK, by, (e - c + 1) * CHUNK, bh);
      c = e + 1;
    }
  }
  tx0 = W; ty0 = H; tx1 = 0; ty1 = 0;
}

void flushAll() {
  if (!g) return;
  for (int y = 0; y < H; y += BAND) pushRegion(0, y, W, BAND);
  tx0 = W; ty0 = H; tx1 = 0; ty1 = 0;
}

// Background scrub for glitch self-heal. The diff in flush() marks a pushed
// region as "sent" (front == back), so a pixel corrupted on the SPI wire is
// never redrawn and stays frozen on the panel (a stray white speck or line).
// heal() re-pushes one rotating band from the back buffer every ~16 ms, so any
// such glitch is repainted within ~1 s. It writes the exact same pixels the
// panel should already show, so there is no visible change; one 320x8 band is
// ~1.5 ms at 40 MHz, so there is no meaningful speed cost. Call it every loop.
void heal() {
  if (!g) return;
  const uint32_t now = millis();
  if (now - lastHealMs < HEAL_INTERVAL_MS) return;
  lastHealMs = now;
  const int bands = H / BAND;
  // Repaint two bands per pass so a full-screen heal completes in ~0.5 s;
  // still only ~3 ms of SPI at 40 MHz, so no visible cost.
  for (int k = 0; k < 2; k++) {
    pushRegion(0, healBand * BAND, W, BAND);
    healBand = (healBand + 1) % bands;
  }
}

void dump(Stream &out, bool fromBack, int x, int y, int w, int h) {
  if (!clipRect(x, y, w, h)) return;
  const uint16_t *src = fromBack ? back : front;
  out.printf("\nIMG %d %d %d %d\n", x, y, w, h);
  uint8_t buf[300];
  int n = 0;
  uint16_t run = 0;
  int count = 0;
  auto emit = [&]() {
    buf[n++] = (uint8_t)count;
    buf[n++] = run & 0xFF;
    buf[n++] = run >> 8;
    if (n >= 297) { out.write(buf, n); n = 0; }
  };
  for (int j = 0; j < h; j++) {
    const uint16_t *row = src + (y + j) * W + x;
    for (int i = 0; i < w; i++) {
      uint16_t c = row[i];
      if (count && (c != run || count == 255)) { emit(); count = 0; }
      run = c;
      count++;
    }
  }
  if (count) emit();
  if (n) out.write(buf, n);
  out.print("\nEND\n");
}

} // namespace rd

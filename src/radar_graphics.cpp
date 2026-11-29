#include "radar_graphics.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace BadgeRadar {
namespace {

constexpr int kCenter = 233;
constexpr float kCenterF = 232.5f;
constexpr int kPanelRadius = 233;
constexpr int kPanelRadiusSq = kPanelRadius * kPanelRadius;

// Refined OLED Obsidian palette
constexpr uint16_t kVoidBg = 0x0021;       // #020408 near-pure OLED black-navy
constexpr uint16_t kObsidianGlass = 0x0883; // #09101C translucent card tint
constexpr uint16_t kSlateRing = 0x1947;     // #1A293B delicate hairline ring
constexpr uint16_t kTickDim = 0x29E9;       // #293D4D subtle bezel tick
constexpr uint16_t kTickBright = 0x6D94;    // #6BB3A6 crisp cardinal tick
constexpr uint16_t kTextWhite = 0xFFFF;
constexpr uint16_t kTextSilver = 0xDF1E;    // #DCE3F2 soft cool white
constexpr uint16_t kTextMuted = 0x8D38;     // #8DA6C5 tactical steel
constexpr uint16_t kGoldRadiant = 0xFEA8;   // #FFD543 Lv.3 highlight gold

// Compact 5x7 ASCII bitmap font (32..126), column-major, LSB = top pixel.
constexpr uint8_t kFont5x7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, // ' '
    {0x00, 0x00, 0x5F, 0x00, 0x00}, // '!'
    {0x00, 0x07, 0x00, 0x07, 0x00}, // '"'
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, // '#'
    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, // '$'
    {0x23, 0x13, 0x08, 0x64, 0x62}, // '%'
    {0x36, 0x49, 0x55, 0x22, 0x50}, // '&'
    {0x00, 0x05, 0x03, 0x00, 0x00}, // '''
    {0x00, 0x1C, 0x22, 0x41, 0x00}, // '('
    {0x00, 0x41, 0x22, 0x1C, 0x00}, // ')'
    {0x14, 0x08, 0x3E, 0x08, 0x14}, // '*'
    {0x08, 0x08, 0x3E, 0x08, 0x08}, // '+'
    {0x00, 0x50, 0x30, 0x00, 0x00}, // ','
    {0x08, 0x08, 0x08, 0x08, 0x08}, // '-'
    {0x00, 0x60, 0x60, 0x00, 0x00}, // '.'
    {0x20, 0x10, 0x08, 0x04, 0x02}, // '/'
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, // '0'
    {0x00, 0x42, 0x7F, 0x40, 0x00}, // '1'
    {0x42, 0x61, 0x51, 0x49, 0x46}, // '2'
    {0x21, 0x41, 0x45, 0x4B, 0x31}, // '3'
    {0x18, 0x14, 0x12, 0x7F, 0x10}, // '4'
    {0x27, 0x45, 0x45, 0x45, 0x39}, // '5'
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, // '6'
    {0x01, 0x71, 0x09, 0x05, 0x03}, // '7'
    {0x36, 0x49, 0x49, 0x49, 0x36}, // '8'
    {0x06, 0x49, 0x49, 0x29, 0x1E}, // '9'
    {0x00, 0x36, 0x36, 0x00, 0x00}, // ':'
    {0x00, 0x56, 0x36, 0x00, 0x00}, // ';'
    {0x08, 0x14, 0x22, 0x41, 0x00}, // '<'
    {0x14, 0x14, 0x14, 0x14, 0x14}, // '='
    {0x00, 0x41, 0x22, 0x14, 0x08}, // '>'
    {0x02, 0x01, 0x51, 0x09, 0x06}, // '?'
    {0x32, 0x49, 0x79, 0x41, 0x3E}, // '@'
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, // 'A'
    {0x7F, 0x49, 0x49, 0x49, 0x36}, // 'B'
    {0x3E, 0x41, 0x41, 0x41, 0x22}, // 'C'
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, // 'D'
    {0x7F, 0x49, 0x49, 0x49, 0x41}, // 'E'
    {0x7F, 0x09, 0x09, 0x09, 0x01}, // 'F'
    {0x3E, 0x41, 0x49, 0x49, 0x7A}, // 'G'
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, // 'H'
    {0x00, 0x41, 0x7F, 0x41, 0x00}, // 'I'
    {0x20, 0x40, 0x41, 0x3F, 0x01}, // 'J'
    {0x7F, 0x08, 0x14, 0x22, 0x41}, // 'K'
    {0x7F, 0x40, 0x40, 0x40, 0x40}, // 'L'
    {0x7F, 0x02, 0x0C, 0x02, 0x7F}, // 'M'
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, // 'N'
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, // 'O'
    {0x7F, 0x09, 0x09, 0x09, 0x06}, // 'P'
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, // 'Q'
    {0x7F, 0x09, 0x19, 0x29, 0x46}, // 'R'
    {0x46, 0x49, 0x49, 0x49, 0x31}, // 'S'
    {0x01, 0x01, 0x7F, 0x01, 0x01}, // 'T'
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, // 'U'
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, // 'V'
    {0x3F, 0x40, 0x38, 0x40, 0x3F}, // 'W'
    {0x63, 0x14, 0x08, 0x14, 0x63}, // 'X'
    {0x07, 0x08, 0x70, 0x08, 0x07}, // 'Y'
    {0x61, 0x51, 0x49, 0x45, 0x43}, // 'Z'
    {0x00, 0x7F, 0x41, 0x41, 0x00}, // '['
    {0x02, 0x04, 0x08, 0x10, 0x20}, // '\'
    {0x00, 0x41, 0x41, 0x7F, 0x00}, // ']'
    {0x04, 0x02, 0x01, 0x02, 0x04}, // '^'
    {0x40, 0x40, 0x40, 0x40, 0x40}, // '_'
    {0x00, 0x01, 0x02, 0x04, 0x00}, // '`'
    {0x20, 0x54, 0x54, 0x54, 0x78}, // 'a'
    {0x7F, 0x48, 0x44, 0x44, 0x38}, // 'b'
    {0x38, 0x44, 0x44, 0x44, 0x20}, // 'c'
    {0x38, 0x44, 0x44, 0x48, 0x7F}, // 'd'
    {0x38, 0x54, 0x54, 0x54, 0x18}, // 'e'
    {0x08, 0x7E, 0x09, 0x01, 0x02}, // 'f'
    {0x0C, 0x52, 0x52, 0x52, 0x3E}, // 'g'
    {0x7F, 0x08, 0x04, 0x04, 0x78}, // 'h'
    {0x00, 0x44, 0x7D, 0x40, 0x00}, // 'i'
    {0x20, 0x40, 0x44, 0x3D, 0x00}, // 'j'
    {0x7F, 0x10, 0x28, 0x44, 0x00}, // 'k'
    {0x00, 0x41, 0x7F, 0x40, 0x00}, // 'l'
    {0x7C, 0x04, 0x18, 0x04, 0x78}, // 'm'
    {0x7C, 0x08, 0x04, 0x04, 0x78}, // 'n'
    {0x38, 0x44, 0x44, 0x44, 0x38}, // 'o'
    {0x7C, 0x14, 0x14, 0x14, 0x08}, // 'p'
    {0x08, 0x14, 0x14, 0x18, 0x7C}, // 'q'
    {0x7C, 0x08, 0x04, 0x04, 0x08}, // 'r'
    {0x48, 0x54, 0x54, 0x54, 0x20}, // 's'
    {0x04, 0x3F, 0x44, 0x40, 0x20}, // 't'
    {0x3C, 0x40, 0x40, 0x20, 0x7C}, // 'u'
    {0x1C, 0x20, 0x40, 0x20, 0x1C}, // 'v'
    {0x3C, 0x40, 0x30, 0x40, 0x3C}, // 'w'
    {0x44, 0x28, 0x10, 0x28, 0x44}, // 'x'
    {0x0C, 0x50, 0x50, 0x50, 0x3C}, // 'y'
    {0x44, 0x64, 0x54, 0x4C, 0x44}, // 'z'
    {0x00, 0x08, 0x36, 0x41, 0x00}, // '{'
    {0x00, 0x00, 0x7F, 0x00, 0x00}, // '|'
    {0x00, 0x41, 0x36, 0x08, 0x00}, // '}'
    {0x10, 0x08, 0x08, 0x10, 0x08}, // '~'
};

bool tablesReady = false;
int16_t rowStart[kPanelHeight];
int16_t rowEnd[kPanelHeight];
int16_t sinLut[360];
int16_t cosLut[360];

void ensureTables() {
  if (tablesReady) return;
  for (int y = 0; y < kPanelHeight; ++y) {
    const float dy = static_cast<float>(y) - kCenterF;
    const float inside = static_cast<float>(kPanelRadiusSq) - dy * dy;
    if (inside <= 0.0f) {
      rowStart[y] = kPanelWidth;
      rowEnd[y] = 0;
    } else {
      const float half = sqrtf(inside);
      int left = static_cast<int>(ceilf(kCenterF - half));
      int right = static_cast<int>(floorf(kCenterF + half));
      if (left < 0) left = 0;
      if (right >= kPanelWidth) right = kPanelWidth - 1;
      rowStart[y] = static_cast<int16_t>(left);
      rowEnd[y] = static_cast<int16_t>(right + 1);
    }
  }
  constexpr float kPi = 3.14159265358979323846f;
  for (int deg = 0; deg < 360; ++deg) {
    const float rad = static_cast<float>(deg) * (kPi / 180.0f);
    sinLut[deg] = static_cast<int16_t>(lroundf(sinf(rad) * 16384.0f));
    cosLut[deg] = static_cast<int16_t>(lroundf(cosf(rad) * 16384.0f));
  }
  tablesReady = true;
}

inline bool insidePanel(int x, int y) {
  return y >= 0 && y < kPanelHeight && x >= rowStart[y] && x < rowEnd[y];
}

inline void putBlend(uint16_t *pixels, int x, int y, uint16_t color, uint8_t alpha) {
  if (!alpha || !insidePanel(x, y)) return;
  uint16_t &dst = pixels[y * kPanelWidth + x];
  dst = alpha == 255U ? color : blend565(dst, color, alpha);
}

inline void putGlow(uint16_t *pixels, int x, int y, uint16_t color, uint8_t intensity) {
  if (!intensity || !insidePanel(x, y)) return;
  uint16_t &dst = pixels[y * kPanelWidth + x];
  dst = addGlow565(dst, color, intensity);
}

inline uint8_t easeOutCubic8(uint32_t t, uint32_t duration) {
  if (t >= duration) return 255U;
  const uint32_t inv = 255U - (t * 255U / duration);
  const uint32_t cubed = (inv * inv * inv) / (255U * 255U);
  return static_cast<uint8_t>(255U - cubed);
}

inline uint8_t smoothPulse(uint32_t ms, uint32_t periodMs, uint8_t minVal, uint8_t maxVal) {
  const unsigned deg = static_cast<unsigned>((ms % periodMs) * 360U / periodMs);
  const int s = (static_cast<int>(sinLut[deg]) + 16384) >> 7; // 0..256
  return static_cast<uint8_t>(minVal + (static_cast<int>(maxVal - minVal) * s) / 256);
}

// Fast anti-aliased glowing ring using squared-radius distance without sqrtf.
void drawGlowRing(uint16_t *pixels, int cx, int cy, int radius, int halfWidth,
                  uint16_t primary, uint16_t secondary, bool dualTone,
                  uint8_t maxAlpha, bool additive) {
  if (!maxAlpha || radius <= 0 || halfWidth <= 0) return;
  const int rOuter = radius + halfWidth;
  const int rInner = radius > halfWidth ? radius - halfWidth : 0;
  const int rOuterSq = rOuter * rOuter;
  const int rInnerSq = rInner * rInner;
  const int rSq = radius * radius;
  const int band = 2 * radius * halfWidth;
  if (band <= 0) return;

  const int yMin = std::max(0, cy - rOuter);
  const int yMax = std::min(kPanelHeight - 1, cy + rOuter);

  for (int y = yMin; y <= yMax; ++y) {
    const int dy = y - cy;
    const int dy2 = dy * dy;
    const int xMin = std::max(static_cast<int>(rowStart[y]), cx - rOuter);
    const int xMax = std::min(static_cast<int>(rowEnd[y]) - 1, cx + rOuter);
    if (xMin > xMax) continue;

    // Skip the hollow interior span when inside rInner.
    int holeLeft = xMax + 1;
    int holeRight = xMin - 1;
    if (rInner > 2 && dy2 < rInnerSq) {
      const int dxHole = static_cast<int>(sqrtf(static_cast<float>(rInnerSq - dy2)));
      holeLeft = cx - dxHole + 1;
      holeRight = cx + dxHole - 1;
    }

    uint16_t *row = pixels + y * kPanelWidth;
    for (int x = xMin; x <= xMax; ++x) {
      if (x >= holeLeft && x <= holeRight) {
        x = holeRight;
        continue;
      }
      const int dx = x - cx;
      const int d2 = dx * dx + dy2;
      if (d2 > rOuterSq || d2 < rInnerSq) continue;
      int diff = d2 - rSq;
      if (diff < 0) diff = -diff;
      if (diff >= band) continue;
      // Quadratic smooth falloff gives a crisp luminous core + delicate AMOLED bloom.
      const uint32_t lin = static_cast<uint32_t>(band - diff) * 255U / static_cast<uint32_t>(band);
      const uint32_t shaped = (lin * lin + (lin << 7)) / 383U;
      const uint8_t alpha = static_cast<uint8_t>((shaped * maxAlpha) / 255U);
      if (!alpha) continue;
      uint16_t color = primary;
      if (dualTone) {
        // Smooth diagonal aurora mix across the circular rim.
        int mix = 128 + ((dx - dy) * 127) / (radius + 1);
        if (mix < 0) mix = 0;
        if (mix > 255) mix = 255;
        color = blend565(primary, secondary, static_cast<uint8_t>(mix));
      }
      row[x] = additive ? addGlow565(row[x], color, alpha) : blend565(row[x], color, alpha);
    }
  }
}

// Soft radial glowing orb (for radar blips and live indicator dots).
void drawGlowOrb(uint16_t *pixels, int cx, int cy, int coreRadius, int haloRadius,
                 uint16_t color, uint8_t haloIntensity) {
  const int rSq = haloRadius * haloRadius;
  const int coreSq = coreRadius * coreRadius;
  const int yMin = std::max(0, cy - haloRadius);
  const int yMax = std::min(kPanelHeight - 1, cy + haloRadius);
  for (int y = yMin; y <= yMax; ++y) {
    const int dy = y - cy;
    const int dy2 = dy * dy;
    const int xMin = std::max(static_cast<int>(rowStart[y]), cx - haloRadius);
    const int xMax = std::min(static_cast<int>(rowEnd[y]) - 1, cx + haloRadius);
    uint16_t *row = pixels + y * kPanelWidth;
    for (int x = xMin; x <= xMax; ++x) {
      const int dx = x - cx;
      const int d2 = dx * dx + dy2;
      if (d2 > rSq) continue;
      if (d2 <= coreSq) {
        const uint8_t whiteMix = static_cast<uint8_t>(220U - (d2 * 120U) / (coreSq + 1U));
        row[x] = blend565(color, kTextWhite, whiteMix);
      } else {
        const uint32_t rem = static_cast<uint32_t>(rSq - d2) * 255U / static_cast<uint32_t>(rSq - coreSq + 1);
        const uint8_t glow = static_cast<uint8_t>((rem * rem * haloIntensity) / (255U * 255U));
        row[x] = addGlow565(row[x], color, glow);
      }
    }
  }
}

// Translucent frosted obsidian pill with subtle specular top sheen and anti-aliased border.
void drawGlassPill(uint16_t *pixels, int x, int y, int width, int height, int radius,
                   uint16_t tintColor, uint8_t fillAlpha, uint16_t borderColor,
                   uint8_t borderAlpha, bool topSheen = true) {
  if (width <= 0 || height <= 0 || (!fillAlpha && !borderAlpha)) return;
  if (radius * 2 > width) radius = width / 2;
  if (radius * 2 > height) radius = height / 2;
  const int innerX0 = x + radius;
  const int innerX1 = x + width - 1 - radius;
  const int innerY0 = y + radius;
  const int innerY1 = y + height - 1 - radius;
  const float rOuter = static_cast<float>(radius);

  const int yMin = std::max(0, y);
  const int yMax = std::min(kPanelHeight - 1, y + height - 1);
  for (int py = yMin; py <= yMax; ++py) {
    const int xMin = std::max(static_cast<int>(rowStart[py]), x);
    const int xMax = std::min(static_cast<int>(rowEnd[py]) - 1, x + width - 1);
    if (xMin > xMax) continue;
    uint16_t *row = pixels + py * kPanelWidth;
    const int ry = py - y;
    const int cy = py < innerY0 ? innerY0 : (py > innerY1 ? innerY1 : py);
    const int dy = py - cy;
    const int dy2 = dy * dy;

    for (int px = xMin; px <= xMax; ++px) {
      const int cx = px < innerX0 ? innerX0 : (px > innerX1 ? innerX1 : px);
      const int dx = px - cx;
      uint8_t coverage = 255U;
      uint8_t borderCov = 0U;

      if (dx != 0 && dy != 0) {
        const float dist = sqrtf(static_cast<float>(dx * dx + dy2));
        if (dist > rOuter + 0.5f) continue;
        if (dist > rOuter - 0.5f) {
          coverage = static_cast<uint8_t>((rOuter + 0.5f - dist) * 255.0f);
        }
        const float edgeDist = fabsf(dist - (rOuter - 0.5f));
        if (edgeDist < 1.15f) {
          borderCov = static_cast<uint8_t>((1.15f - edgeDist) * (255.0f / 1.15f));
        }
      } else {
        const bool edge = (px == x || px == x + width - 1 || py == y || py == y + height - 1);
        borderCov = edge ? 255U : 0U;
      }

      const uint8_t effFill = static_cast<uint8_t>((static_cast<uint32_t>(fillAlpha) * coverage) / 255U);
      uint16_t pixel = blend565(row[px], tintColor, effFill);
      if (topSheen && ry < height / 3) {
        const uint8_t sheen = static_cast<uint8_t>(
            ((height / 3 - ry) * 24 * coverage) / ((height / 3 + 1) * 255));
        pixel = addGlow565(pixel, kTextWhite, sheen);
      }
      if (borderCov > 0 && borderAlpha > 0) {
        const uint8_t halfWeight = (ry < height / 2)
            ? borderAlpha
            : static_cast<uint8_t>(borderAlpha * 3U / 5U);
        const uint8_t effBorder = static_cast<uint8_t>((static_cast<uint32_t>(halfWeight) * borderCov) / 255U);
        pixel = blend565(pixel, borderColor, effBorder);
      }
      row[px] = pixel;
    }
  }
}

void drawLineAA(uint16_t *pixels, int x0, int y0, int x1, int y1,
                uint16_t color, uint8_t alpha, bool additive = false) {
  int dx = x1 - x0;
  int dy = y1 - y0;
  const int steps = std::max(dx < 0 ? -dx : dx, dy < 0 ? -dy : dy);
  if (steps == 0) {
    if (additive) putGlow(pixels, x0, y0, color, alpha);
    else putBlend(pixels, x0, y0, color, alpha);
    return;
  }
  const int32_t sx = (dx << 16) / steps;
  const int32_t sy = (dy << 16) / steps;
  int32_t px = x0 << 16;
  int32_t py = y0 << 16;
  for (int i = 0; i <= steps; ++i) {
    const int ix = px >> 16;
    const int iy = py >> 16;
    if (additive) putGlow(pixels, ix, iy, color, alpha);
    else putBlend(pixels, ix, iy, color, alpha);
    px += sx;
    py += sy;
  }
}

int measureTextWidth(const char *text, uint8_t scale, uint8_t tracking = 1) {
  if (!text || !*text) return 0;
  const int count = static_cast<int>(strlen(text));
  const int advance = (5 + tracking) * scale;
  return count * advance - tracking * scale;
}

void drawText(uint16_t *pixels, const char *text, int x, int y,
              uint8_t scale, uint16_t color, uint8_t alpha = 255U,
              bool shadow = true, uint8_t tracking = 1) {
  if (!text || !*text || !alpha || !scale) return;
  const int advance = (5 + tracking) * scale;
  int cursorX = x;
  for (const char *p = text; *p; ++p) {
    unsigned char ch = static_cast<unsigned char>(*p);
    if (ch < 32 || ch > 126) ch = '?';
    const uint8_t *cols = kFont5x7[ch - 32];
    for (int col = 0; col < 5; ++col) {
      const uint8_t bits = cols[col];
      for (int row = 0; row < 7; ++row) {
        if (!(bits & (1U << row))) continue;
        const int px = cursorX + col * scale;
        const int py = y + row * scale;
        if (shadow) {
          for (int sy = 0; sy < scale; ++sy) {
            for (int sx = 0; sx < scale; ++sx) {
              putBlend(pixels, px + sx + 1, py + sy + 1, kVoidBg,
                       static_cast<uint8_t>(alpha * 3U / 5U));
            }
          }
        }
        for (int sy = 0; sy < scale; ++sy) {
          for (int sx = 0; sx < scale; ++sx) {
            putBlend(pixels, px + sx, py + sy, color, alpha);
          }
        }
      }
    }
    cursorX += advance;
  }
}

void drawCenteredText(uint16_t *pixels, const char *text, int centerX, int y,
                      uint8_t scale, uint16_t color, uint8_t alpha = 255U,
                      bool shadow = true, uint8_t tracking = 1) {
  const int w = measureTextWidth(text, scale, tracking);
  drawText(pixels, text, centerX - w / 2, y, scale, color, alpha, shadow, tracking);
}

void drawDiamond(uint16_t *pixels, int cx, int cy, int r, uint16_t color, uint8_t alpha) {
  for (int dy = -r; dy <= r; ++dy) {
    const int span = r - (dy < 0 ? -dy : dy);
    for (int dx = -span; dx <= span; ++dx) {
      putBlend(pixels, cx + dx, cy + dy, color, alpha);
    }
  }
}

void drawSignalBars(uint16_t *pixels, int x, int yBottom, int8_t rssi,
                    uint16_t activeColor, uint8_t alpha) {
  const int lit = rssi >= -55 ? 4 : rssi >= -66 ? 3 : rssi >= -78 ? 2 : 1;
  for (int i = 0; i < 4; ++i) {
    const int h = 5 + i * 3;
    const int bx = x + i * 6;
    const int by = yBottom - h;
    const uint16_t c = i < lit ? activeColor : kTickDim;
    const uint8_t a = i < lit ? alpha : static_cast<uint8_t>(alpha / 2U);
    for (int py = by; py < yBottom; ++py) {
      for (int px = bx; px < bx + 4; ++px) {
        putBlend(pixels, px, py, c, a);
      }
    }
  }
}

void fillCircularObsidian(uint16_t *pixels, uint16_t centerTint) {
  ensureTables();
  memset(pixels, 0, static_cast<size_t>(kPanelWidth) * kPanelHeight * sizeof(uint16_t));
  // 4x4 Bayer ordered dither matrix eliminates RGB565 radial banding on AMOLED.
  static constexpr uint8_t kBayer4[4][4] = {
      {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  const uint32_t bgR = (kVoidBg >> 11) & 0x1FU;
  const uint32_t bgG = (kVoidBg >> 5) & 0x3FU;
  const uint32_t bgB = kVoidBg & 0x1FU;
  const uint32_t fgR = (centerTint >> 11) & 0x1FU;
  const uint32_t fgG = (centerTint >> 5) & 0x3FU;
  const uint32_t fgB = centerTint & 0x1FU;
  const uint64_t denom = static_cast<uint64_t>(kPanelRadiusSq) * kPanelRadiusSq;

  for (int y = 0; y < kPanelHeight; ++y) {
    const int x0 = rowStart[y];
    const int x1 = rowEnd[y];
    if (x0 >= x1) continue;
    const int dy = y - kCenter;
    const int dy2 = dy * dy;
    uint16_t *row = pixels + y * kPanelWidth;
    const uint8_t *bayerRow = kBayer4[y & 3];
    for (int x = x0; x < x1; ++x) {
      const int dx = x - kCenter;
      const int d2 = dx * dx + dy2;
      const int falloff = kPanelRadiusSq - d2;
      if (falloff > 0) {
        const uint32_t a = static_cast<uint32_t>(
            (static_cast<uint64_t>(falloff) * falloff * 42ULL) / denom);
        const uint32_t inv = 255U - a;
        const uint32_t dither = static_cast<uint32_t>(bayerRow[x & 3]) * 16U;
        uint32_t r = (bgR * inv + fgR * a + dither) / 255U;
        uint32_t g = (bgG * inv + fgG * a + dither) / 255U;
        uint32_t b = (bgB * inv + fgB * a + dither) / 255U;
        if (r > 31U) r = 31U;
        if (g > 63U) g = 63U;
        if (b > 31U) b = 31U;
        row[x] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
      } else {
        row[x] = kVoidBg;
      }
    }
  }
}

void buildPrimaryGameTitle(const MatchResult &match, char *out, size_t outSize) {
  if (match.primaryGameBit >= 0) {
    const GameDescriptor *first = findGame(static_cast<uint8_t>(match.primaryGameBit));
    const char *label = first ? first->label : "GAMER";
    if (match.sharedGameCount > 1) {
      snprintf(out, outSize, "%s +%u", label, static_cast<unsigned>(match.sharedGameCount - 1U));
    } else {
      snprintf(out, outSize, "%s", label);
    }
    return;
  }
  if (match.sharedCustomCount > 0) {
    snprintf(out, outSize, "SECRET TAG");
  } else {
    snprintf(out, outSize, "BADGE PEER");
  }
}

}  // namespace

uint16_t blend565(uint16_t bg, uint16_t fg, uint8_t alpha) {
  if (alpha == 0) return bg;
  if (alpha == 255) return fg;
  const uint32_t a = alpha;
  const uint32_t inv = 255U - a;
  const uint32_t bgR = (bg >> 11) & 0x1FU;
  const uint32_t bgG = (bg >> 5) & 0x3FU;
  const uint32_t bgB = bg & 0x1FU;
  const uint32_t fgR = (fg >> 11) & 0x1FU;
  const uint32_t fgG = (fg >> 5) & 0x3FU;
  const uint32_t fgB = fg & 0x1FU;
  const uint32_t r = (bgR * inv + fgR * a + 127U) / 255U;
  const uint32_t g = (bgG * inv + fgG * a + 127U) / 255U;
  const uint32_t b = (bgB * inv + fgB * a + 127U) / 255U;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

uint16_t addGlow565(uint16_t bg, uint16_t glow, uint8_t intensity) {
  if (intensity == 0) return bg;
  const uint32_t k = intensity;
  uint32_t r = ((bg >> 11) & 0x1FU) + ((((glow >> 11) & 0x1FU) * k + 127U) / 255U);
  uint32_t g = ((bg >> 5) & 0x3FU) + ((((glow >> 5) & 0x3FU) * k + 127U) / 255U);
  uint32_t b = (bg & 0x1FU) + (((glow & 0x1FU) * k + 127U) / 255U);
  if (r > 31U) r = 31U;
  if (g > 63U) g = 63U;
  if (b > 31U) b = 31U;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

void renderStandbyRim(uint16_t *pixels, uint32_t nowMs, uint16_t accentColor,
                      size_t nearbyCount) {
  if (!pixels) return;
  ensureTables();
  // Subtle luminous top arc along the glass rim (r = 226..231), 36 degrees wide.
  const uint8_t pulse = smoothPulse(nowMs, nearbyCount ? 1400U : 3200U,
                                    nearbyCount ? 110U : 55U, nearbyCount ? 220U : 135U);
  const int rInnerSq = 225 * 225;
  const int rOuterSq = 232 * 232;
  const int halfSpan = nearbyCount ? 64 : 44;
  for (int y = 0; y <= 26; ++y) {
    const int dy = y - kCenter;
    const int dy2 = dy * dy;
    const int xMin = std::max(static_cast<int>(rowStart[y]), kCenter - halfSpan);
    const int xMax = std::min(static_cast<int>(rowEnd[y]) - 1, kCenter + halfSpan);
    uint16_t *row = pixels + y * kPanelWidth;
    for (int x = xMin; x <= xMax; ++x) {
      const int dx = x - kCenter;
      const int d2 = dx * dx + dy2;
      if (d2 < rInnerSq || d2 > rOuterSq) continue;
      const int adx = dx < 0 ? -dx : dx;
      const uint8_t horiz = static_cast<uint8_t>((halfSpan - adx) * 255 / halfSpan);
      const uint8_t intensity = static_cast<uint8_t>((static_cast<uint32_t>(horiz) * pulse) / 255U);
      row[x] = addGlow565(row[x], accentColor, intensity);
    }
  }
}

void renderEncounterOverlay(const uint16_t *basePixels, uint16_t *outputPixels,
                            const AlertEvent &alert, AlertMode mode,
                            uint32_t elapsedMs, uint32_t durationMs) {
  if (!outputPixels) return;
  ensureTables();
  if (durationMs < 800U) durationMs = 800U;

  const uint16_t primary = alert.match.accentColor565;
  const uint16_t secondary = alert.match.tier == MatchTier::Soulmate
                                 ? kGoldRadiant
                                 : alert.match.secondaryColor565;

  if (basePixels) {
    if (basePixels != outputPixels) {
      memcpy(outputPixels, basePixels,
             static_cast<size_t>(kPanelWidth) * kPanelHeight * sizeof(uint16_t));
    }
  } else {
    fillCircularObsidian(outputPixels, primary);
  }

  // Master envelope: smooth fade-in (240ms) and fade-out (480ms).
  uint8_t envelope = 255U;
  if (elapsedMs < 240U) {
    envelope = easeOutCubic8(elapsedMs, 240U);
  } else if (elapsedMs + 480U > durationMs) {
    const uint32_t rem = elapsedMs < durationMs ? durationMs - elapsedMs : 0U;
    envelope = static_cast<uint8_t>((rem * 255U) / 480U);
  }
  if (!envelope) return;

  // 1. Expanding resonance wave(s) during the opening 1.4 seconds.
  const bool multiWave = alert.match.tier != MatchTier::Signal;
  const bool tripleWave = alert.match.tier == MatchTier::Soulmate;
  const uint32_t waveDelays[3] = {0U, 240U, 480U};
  const int waveCount = tripleWave ? 3 : (multiWave ? 2 : 1);
  for (int w = 0; w < waveCount; ++w) {
    if (elapsedMs < waveDelays[w]) continue;
    const uint32_t wt = elapsedMs - waveDelays[w];
    constexpr uint32_t kWaveLife = 1050U;
    if (wt >= kWaveLife) continue;
    const uint8_t prog = easeOutCubic8(wt, kWaveLife);
    const int radius = 38 + (static_cast<int>(prog) * 190) / 255;
    const uint8_t fade = static_cast<uint8_t>(255U - prog);
    const uint8_t alpha = static_cast<uint8_t>((static_cast<uint32_t>(fade) * 215U * envelope) / (255U * 255U));
    const uint16_t waveColor = (w == 1) ? secondary : primary;
    drawGlowRing(outputPixels, kCenter, kCenter, radius, 12, waveColor, secondary,
                 tripleWave && w == 0, alpha, true);
  }

  // 2. Perimeter Aurora Halo hugging the circular AMOLED rim (r = 224, width ±9).
  const uint8_t breathe = smoothPulse(elapsedMs, 1300U, 155U, 245U);
  const uint8_t rimAlpha = static_cast<uint8_t>((static_cast<uint32_t>(breathe) * envelope) / 255U);
  drawGlowRing(outputPixels, kCenter, kCenter, 224, 10, primary, secondary,
               alert.match.tier != MatchTier::Signal, rimAlpha, true);

  // 3. Top floating frosted status pill (used in both Full and Rim modes).
  const uint8_t pillFill = static_cast<uint8_t>((208U * envelope) / 255U);
  const uint8_t pillBorder = static_cast<uint8_t>((175U * envelope) / 255U);
  drawGlassPill(outputPixels, 126, 32, 214, 30, 15, kObsidianGlass, pillFill,
                primary, pillBorder, true);
  // Tier geometric diamond(s) on the left of the top pill.
  const int diamonds = alert.match.tier == MatchTier::Soulmate ? 3
                     : alert.match.tier == MatchTier::Resonance ? 2 : 1;
  for (int d = 0; d < diamonds; ++d) {
    drawDiamond(outputPixels, 144 + d * 10, 47, d == 0 ? 4 : 3,
                d == 0 ? primary : secondary, envelope);
  }
  const char *tierLabel = alert.match.tier == MatchTier::Soulmate ? "SOUL SYNC"
                        : alert.match.tier == MatchTier::Resonance ? "MULTI-MATCH"
                        : "SIGNAL";
  const int labelLeft = 144 + diamonds * 10 + 4;
  const int labelRight = 298;
  drawCenteredText(outputPixels, tierLabel, (labelLeft + labelRight) / 2, 43, 1,
                   kTextWhite, envelope, true, 1);
  drawSignalBars(outputPixels, 302, 54, alert.rssi, primary, envelope);

  if (mode == AlertMode::Rim) {
    // Rim mode stays ultra-minimal: add just a tiny bottom tag pill and leave the picture open.
    char tiny[24];
    buildPrimaryGameTitle(alert.match, tiny, sizeof(tiny));
    char rimText[36];
    snprintf(rimText, sizeof(rimText), "%s  %u%%", tiny, static_cast<unsigned>(alert.match.matchPercent));
    const int pillW = std::min(256, std::max(152, measureTextWidth(rimText, 1, 1) + 40));
    const int pillX = kCenter - pillW / 2;
    drawGlassPill(outputPixels, pillX, 392, pillW, 30, 15, kObsidianGlass, pillFill,
                  primary, pillBorder, true);
    drawCenteredText(outputPixels, rimText, kCenter, 403, 1, kTextWhite, envelope, true, 1);
    return;
  }

  // 4. Bottom floating frosted glass encounter card (y = 288..406, all corners inside r < 224).
  const int cardX = 82;
  const int cardY = 288;
  const int cardW = 302;
  const int cardH = 116;
  const uint8_t cardFill = static_cast<uint8_t>((214U * envelope) / 255U);
  drawGlassPill(outputPixels, cardX, cardY, cardW, cardH, 24, kObsidianGlass, cardFill,
                primary, pillBorder, true);

  // Subtle glowing accent crown bar at top center of the card.
  for (int py = cardY + 6; py < cardY + 9; ++py) {
    for (int px = kCenter - 34; px < kCenter + 34; ++px) {
      const int dist = px > kCenter ? px - kCenter : kCenter - px;
      const uint8_t a = static_cast<uint8_t>(((34 - dist) * envelope) / 34);
      putGlow(outputPixels, px, py, alert.match.tier == MatchTier::Soulmate ? secondary : primary, a);
    }
  }

  // Row 1: Primary matched game title (left) + bold 2x luminous match % badge (right).
  char pct[8];
  snprintf(pct, sizeof(pct), "%u%%", static_cast<unsigned>(alert.match.matchPercent));
  const int pctTextW = measureTextWidth(pct, 2, 1);
  const int badgeW = std::max(64, pctTextW + 20);
  const int badgeX = cardX + cardW - badgeW - 16;
  const int badgeY = cardY + 14;
  drawGlassPill(outputPixels, badgeX, badgeY, badgeW, 30, 15,
                blend565(kObsidianGlass, primary, 105U),
                static_cast<uint8_t>((240U * envelope) / 255U),
                primary, envelope, false);
  drawCenteredText(outputPixels, pct, badgeX + badgeW / 2, badgeY + 8, 2, kTextWhite, envelope, false, 1);

  char title[24];
  buildPrimaryGameTitle(alert.match, title, sizeof(title));
  const int titleBudget = badgeX - (cardX + 20) - 8;
  const uint8_t titleScale = measureTextWidth(title, 2, 1) <= titleBudget ? 2 : 1;
  const int titleY = titleScale == 2 ? cardY + 22 : cardY + 25;
  drawText(outputPixels, title, cardX + 20, titleY, titleScale, kTextWhite, envelope, true, 1);

  // Hairline divider
  const uint8_t divAlpha = static_cast<uint8_t>((58U * envelope) / 255U);
  for (int px = cardX + 20; px < cardX + cardW - 20; ++px) {
    putBlend(outputPixels, px, cardY + 51, primary, divAlpha);
  }

  // Row 2: Peer display name (or Secret Tag highlight + display name).
  char peerName[24];
  formatDisplayName(alert.nickname, alert.rollingId, peerName, sizeof(peerName));
  if (alert.match.sharedCustomCount > 0) {
    char resonanceLine[40];
    snprintf(resonanceLine, sizeof(resonanceLine), "TAG SYNC: %s", peerName);
    const uint8_t subScale = measureTextWidth(resonanceLine, 2, 1) <= 262 ? 2 : 1;
    drawText(outputPixels, resonanceLine, cardX + 20, cardY + 60, subScale,
             kGoldRadiant, envelope, true, 1);
  } else {
    const uint8_t nameScale = measureTextWidth(peerName, 2, 1) <= 262 ? 2 : 1;
    drawText(outputPixels, peerName, cardX + 20, cardY + 60, nameScale,
             kTextSilver, envelope, true, 1);
  }

  // Row 3: Secondary matched game / proximity & RSSI + encounter count.
  char footerLeft[36];
  if (alert.match.secondaryGameBit >= 0) {
    const GameDescriptor *second = findGame(static_cast<uint8_t>(alert.match.secondaryGameBit));
    snprintf(footerLeft, sizeof(footerLeft), "+%s  %s %ddBm",
             second ? second->label : "MORE",
             proximityText(alert.proximity), static_cast<int>(alert.rssi));
  } else {
    snprintf(footerLeft, sizeof(footerLeft), "%s  %ddBm",
             proximityText(alert.proximity), static_cast<int>(alert.rssi));
  }
  drawText(outputPixels, footerLeft, cardX + 20, cardY + 89, 1, kTextMuted, envelope, true, 1);

  char seqText[24];
  uint16_t seqColor = primary;
  if (alert.autoMutedNow) {
    snprintf(seqText, sizeof(seqText), "3/3 AUTO MUTE");
    seqColor = kGoldRadiant;
  } else if (alert.peerStatus == PeerStatus::Whitelisted) {
    snprintf(seqText, sizeof(seqText), "KEEP #%lu", static_cast<unsigned long>(alert.sequence));
    seqColor = kGoldRadiant;
  } else if (alert.strikeCount > 0 && alert.strikeCount <= kDefaultStrikeLimit) {
    snprintf(seqText, sizeof(seqText), "%u/%u #%lu",
             static_cast<unsigned>(alert.strikeCount),
             static_cast<unsigned>(kDefaultStrikeLimit),
             static_cast<unsigned long>(alert.sequence));
  } else {
    snprintf(seqText, sizeof(seqText), "#%lu", static_cast<unsigned long>(alert.sequence));
  }
  const int seqW = measureTextWidth(seqText, 1, 1);
  drawText(outputPixels, seqText, cardX + cardW - 20 - seqW, cardY + 89, 1, seqColor, envelope, true, 1);
}

void renderRadarScope(uint16_t *outputPixels, uint32_t nowMs, const Profile &profile,
                      const LivePeerTrack *tracks, size_t trackCount,
                      uint32_t totalEncounters) {
  if (!outputPixels) return;
  ensureTables();

  uint16_t themePrimary = 0x3EDF;   // Rhodes Cyan default
  uint16_t themeSecondary = 0xF5C8; // Tactical Amber
  if (profile.accentRgb != 0) {
    themePrimary = rgb888To565(profile.accentRgb);
  } else if (const int firstBit = lowestBit64(profile.gameMask); firstBit >= 0) {
    if (const GameDescriptor *game = findGame(static_cast<uint8_t>(firstBit))) {
      themePrimary = game->primaryColor;
      themeSecondary = game->secondaryColor;
    }
  }

  // 1. Deep OLED radial obsidian backdrop
  fillCircularObsidian(outputPixels, themePrimary);

  // 2. Smooth 54-degree sweeping radar beam using fast half-plane cross products (zero atan2f!)
  const int sweepDeg = static_cast<int>((nowMs / 10U) % 360U);
  const int trailDeg = (sweepDeg + 360 - 54) % 360;
  const int32_t leadX = cosLut[sweepDeg];
  const int32_t leadY = sinLut[sweepDeg];
  const int32_t trailX = cosLut[trailDeg];
  const int32_t trailY = sinLut[trailDeg];

  constexpr int kScopeMaxR = 204;
  constexpr int kScopeMaxRSq = kScopeMaxR * kScopeMaxR;
  constexpr int kScopeMinRSq = 14 * 14;
  for (int y = kCenter - kScopeMaxR; y <= kCenter + kScopeMaxR; ++y) {
    const int dy = y - kCenter;
    const int dy2 = dy * dy;
    const int xMin = std::max(static_cast<int>(rowStart[y]), kCenter - kScopeMaxR);
    const int xMax = std::min(static_cast<int>(rowEnd[y]) - 1, kCenter + kScopeMaxR);
    uint16_t *row = outputPixels + y * kPanelWidth;
    for (int x = xMin; x <= xMax; ++x) {
      const int dx = x - kCenter;
      const int d2 = dx * dx + dy2;
      if (d2 > kScopeMaxRSq || d2 < kScopeMinRSq) continue;
      // Positive crossLead means pixel is behind the leading ray (clockwise sweep).
      const int32_t crossLead = dy * leadX - dx * leadY;
      if (crossLead > 0) continue;
      const int32_t crossTrail = dy * trailX - dx * trailY;
      if (crossTrail < 0) continue;
      // Smooth angular fade from trailing edge (0) to leading ray (255).
      const int32_t aLead = -crossLead;
      const int32_t denom = aLead + crossTrail + 1;
      const uint32_t frac = static_cast<uint32_t>(crossTrail) * 255U / static_cast<uint32_t>(denom);
      // Cubic fade gives a sleek, airy phosphor tail instead of a harsh solid wedge.
      const uint32_t tail = (frac * frac * frac) / (255U * 255U);
      const uint8_t intensity = static_cast<uint8_t>((tail * 108U) / 255U);
      if (intensity) row[x] = addGlow565(row[x], themePrimary, intensity);
    }
  }

  // 3. Crisp luminous leading sweep ray
  const int rayX = kCenter + (leadX * kScopeMaxR) / 16384;
  const int rayY = kCenter + (leadY * kScopeMaxR) / 16384;
  drawLineAA(outputPixels, kCenter, kCenter, rayX, rayY, themePrimary, 210U, true);

  // 4. Delicate crosshair axes (broken cleanly around center hub and outer rings)
  for (int d = 18; d <= 202; d += 2) {
    putBlend(outputPixels, kCenter + d, kCenter, themePrimary, 34U);
    putBlend(outputPixels, kCenter - d, kCenter, themePrimary, 34U);
    putBlend(outputPixels, kCenter, kCenter + d, themePrimary, 34U);
    putBlend(outputPixels, kCenter, kCenter - d, themePrimary, 34U);
  }

  // 5. Anti-aliased concentric range rings + outer rim
  drawGlowRing(outputPixels, kCenter, kCenter, 58, 2, themePrimary, themePrimary, false, 68U, true);
  drawGlowRing(outputPixels, kCenter, kCenter, 114, 2, themePrimary, themePrimary, false, 58U, true);
  drawGlowRing(outputPixels, kCenter, kCenter, 170, 2, themePrimary, themePrimary, false, 52U, true);
  drawGlowRing(outputPixels, kCenter, kCenter, 206, 2, kSlateRing, kSlateRing, false, 150U, false);

  // 6. Precision 60-tick circular bezel chronograph scale (r = 214..227)
  for (int i = 0; i < 60; ++i) {
    const int deg = i * 6;
    const bool cardinal = (i % 15 == 0);
    const bool major = (i % 5 == 0);
    const int r0 = cardinal ? 212 : (major ? 216 : 220);
    const int r1 = 227;
    const int x0 = kCenter + (cosLut[deg] * r0) / 16384;
    const int y0 = kCenter + (sinLut[deg] * r0) / 16384;
    const int x1 = kCenter + (cosLut[deg] * r1) / 16384;
    const int y1 = kCenter + (sinLut[deg] * r1) / 16384;
    drawLineAA(outputPixels, x0, y0, x1, y1,
               cardinal ? themePrimary : (major ? kTickBright : kTickDim),
               cardinal ? 215U : (major ? 140U : 85U), cardinal);
  }

  // 7. Central self-beacon orb with gentle breathing halo
  const uint8_t selfPulse = smoothPulse(nowMs, 2000U, 90U, 195U);
  drawGlowRing(outputPixels, kCenter, kCenter, 12, 3, themePrimary, themePrimary, false, selfPulse, true);
  drawGlowOrb(outputPixels, kCenter, kCenter, 4, 11, themePrimary, 180U);

  // 8. Live matched peer blips plotted in polar coordinates
  const LivePeerTrack *featured = nullptr;
  for (size_t i = 0; i < trackCount; ++i) {
    const auto &t = tracks[i];
    if (!t.occupied) continue;
    const bool tMuted = (t.peerStatus == PeerStatus::Muted);
    const bool fMuted = featured && (featured->peerStatus == PeerStatus::Muted);
    if (!featured || (fMuted && !tMuted) ||
        (fMuted == tMuted && (static_cast<uint8_t>(t.tier) > static_cast<uint8_t>(featured->tier) ||
         (t.tier == featured->tier && t.rssi > featured->rssi)))) {
      featured = &t;
    }
    int clampedRssi = t.rssi;
    if (clampedRssi > -42) clampedRssi = -42;
    if (clampedRssi < -92) clampedRssi = -92;
    const int radius = 36 + ((-42 - clampedRssi) * 144) / 50;
    const int deg = t.angleDeg % 360U;
    const int bx = kCenter + (cosLut[deg] * radius) / 16384;
    const int by = kCenter + (sinLut[deg] * radius) / 16384;

    if (tMuted) {
      drawGlowOrb(outputPixels, bx, by, 3, 9, kTickDim, 95U);
      continue;
    }

    const uint16_t blipColor = t.tier == MatchTier::Soulmate ? kGoldRadiant : t.accentColor565;
    // Animated sonar ping ring around each active peer blip.
    const uint32_t pingPhase = (nowMs + i * 430U) % 1600U;
    const int pingR = 8 + static_cast<int>(pingPhase * 20U / 1600U);
    const uint8_t pingA = static_cast<uint8_t>(210U - (pingPhase * 210U / 1600U));
    drawGlowRing(outputPixels, bx, by, pingR, 2, blipColor, t.secondaryColor565,
                 t.tier == MatchTier::Soulmate, pingA, true);
    drawGlowOrb(outputPixels, bx, by, t.tier == MatchTier::Soulmate ? 5 : 4, 15, blipColor, 225U);
  }

  // 9. Top status HUD pill (cleanly inset inside the r=206 bezel ring)
  drawGlassPill(outputPixels, 139, 36, 188, 28, 14, kObsidianGlass, 224U, themePrimary, 165U, true);
  drawGlowOrb(outputPixels, 156, 50, 3, 7, trackCount ? kGoldRadiant : themePrimary, 195U);
  char topText[32];
  if (trackCount > 0) {
    snprintf(topText, sizeof(topText), "RADAR  %u NEARBY", static_cast<unsigned>(trackCount));
  } else {
    snprintf(topText, sizeof(topText), "RADAR  SCANNING");
  }
  drawCenteredText(outputPixels, topText, 240, 46, 1, kTextWhite, 255U, true, 1);

  // 10. Bottom tactical telemetry pill (cleanly inset inside the r=206 bezel ring)
  drawGlassPill(outputPixels, 110, 364, 246, 50, 18, kObsidianGlass, 226U,
                featured ? featured->accentColor565 : themePrimary, 160U, true);
  if (featured) {
    const GameDescriptor *game = featured->primaryGameBit >= 0
                                     ? findGame(static_cast<uint8_t>(featured->primaryGameBit))
                                     : nullptr;
    char line1[32];
    snprintf(line1, sizeof(line1), "%s  %u%%",
             game ? game->label : "TAG SYNC",
             static_cast<unsigned>(featured->matchPercent));
    drawCenteredText(outputPixels, line1, kCenter, 374, 1, kTextWhite, 255U, true, 1);

    char name[20];
    formatDisplayName(featured->nickname, featured->rollingId, name, sizeof(name));
    char line2[48];
    snprintf(line2, sizeof(line2), "%s  %ddBm  #%lu", name,
             static_cast<int>(featured->rssi), static_cast<unsigned long>(totalEncounters));
    drawCenteredText(outputPixels, line2, kCenter, 394, 1, kTextMuted, 255U, true, 1);
  } else {
    const unsigned armedGames = popcount64(profile.gameMask);
    char line1[40];
    snprintf(line1, sizeof(line1), "%u TAGS ARMED  LOG #%lu",
             armedGames, static_cast<unsigned long>(totalEncounters));
    drawCenteredText(outputPixels, line1, kCenter, 375, 1, kTextSilver, 255U, true, 1);
    drawCenteredText(outputPixels, "TAP TO EXIT SCOPE", kCenter, 395, 1, themeSecondary, 225U, true, 1);
  }
}

void renderMenuBackdrop(uint16_t *pixels, uint16_t accentColor) {
  if (!pixels) return;
  fillCircularObsidian(pixels, accentColor);
  drawGlowRing(pixels, kCenter, kCenter, 228, 3, accentColor, accentColor, false, 72U, true);
  drawGlowRing(pixels, kCenter, kCenter, 220, 1, kSlateRing, kSlateRing, false, 120U, false);
}

void renderGlassButton(uint16_t *pixels, int x, int y, int width, int height,
                       uint16_t fillColor, uint16_t borderColor, bool activeAccent) {
  if (!pixels) return;
  ensureTables();
  drawGlassPill(pixels, x, y, width, height, 14, fillColor,
                activeAccent ? 235U : 215U, borderColor, activeAccent ? 210U : 115U, true);
}

}  // namespace BadgeRadar

#include "SleepMoon.h"

#include <BitmapHelpers.h>
#include <BoardConfig.h>

#include <algorithm>
#include <cmath>

#include "images/MoonIcon.h"

namespace sleepmoon {

void origin(const GfxRenderer& renderer, int& x, int& y) {
  int top, right, bottom, left;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  // Clear the rounded bottom corner too: how far its arc cuts in at the icon's bottom row.
  const int radius = BoardConfig::ACTIVE.bottomCornerRadius != 0 ? BoardConfig::ACTIVE.bottomCornerRadius
                                                                 : BoardConfig::ACTIVE.cornerRadius;
  const int d = std::max(0, radius - bottom);
  const int intrusion =
      radius > 0 ? static_cast<int>(std::ceil(radius - std::sqrt(static_cast<float>(radius * radius - d * d)))) : 0;
  x = std::max(left, intrusion);
  y = renderer.getScreenHeight() - bottom - MOONICON_HEIGHT;
}

void draw(const GfxRenderer& renderer, const GfxRenderer::RenderMode mode, const bool absolutePlanes) {
  static_assert(MOONICON_WIDTH == MOONICON_HEIGHT, "the moon is drawn as a square icon");
  constexpr int size = MOONICON_WIDTH;
  constexpr int rowBytes = (size + 7) / 8;
  int x, y;
  origin(renderer, x, y);
  const bool msb = mode == GfxRenderer::GRAYSCALE_MSB;
  for (int row = 0; row < size; row++) {
    for (int col = 0; col < size; col++) {
      // 1bpp, MSB first, bit 0 = ink; the same placement as GfxRenderer::drawIcon.
      const bool ink = ((MoonIcon[row * rowBytes + (col >> 3)] >> (7 - (col & 7))) & 1) == 0;
      const int px = x + (size - 1 - row);
      const int py = y + col;
      if (mode == GfxRenderer::BW) {
        renderer.drawPixel(px, py, ink);
      } else if (absolutePlanes) {
        const auto pixel = grayPlanePixel(ink ? 0 : 3, msb, true);
        if (pixel.write) renderer.drawPixel(px, py, pixel.black);
      } else {
        renderer.drawPixel(px, py, true);  // relative planes: clearing the bit adds no gray
      }
    }
  }
}

}  // namespace sleepmoon

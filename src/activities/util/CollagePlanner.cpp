#include "CollagePlanner.h"

#include <algorithm>
#include <cstring>

uint32_t CollagePlanner::random() {
  // xorshift32: cheap, and good enough to scatter paper.
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

void CollagePlanner::begin(const int width, const int height, const CollageImage* list, const size_t count,
                           const uint32_t seed) {
  images = list;
  screenWidth = std::max(1, width);
  screenHeight = std::max(1, height);
  cell = CELL;
  while (((screenWidth + cell - 1) / cell) * ((screenHeight + cell - 1) / cell) > MAX_CELLS) cell *= 2;
  cols = (screenWidth + cell - 1) / cell;
  rows = (screenHeight + cell - 1) / cell;
  uncovered = cols * rows;
  std::memset(coverage, 0, sizeof(coverage));
  snippets = 0;
  state = seed ? seed : 1;
  nextChosen = 0;
  chosen = 0;
  if (!list || count == 0) return;

  const int imageCount = static_cast<int>(std::min<size_t>(count, UINT16_MAX));
  chosen = MIN_IMAGES + static_cast<int>(random(MAX_IMAGES - MIN_IMAGES + 1));
  for (int i = 0; i < chosen; ++i) {
    if (imageCount < chosen) {
      // Too few images: use each once, then repeat them with other regions.
      chosenImages[i] = static_cast<uint16_t>(i < imageCount ? i : random(imageCount));
      continue;
    }
    // Distinct picks: step past images already taken.
    uint16_t pick = static_cast<uint16_t>(random(imageCount));
    while (std::find(chosenImages, chosenImages + i, pick) != chosenImages + i) {
      pick = static_cast<uint16_t>((pick + 1) % imageCount);
    }
    chosenImages[i] = pick;
  }
}

void CollagePlanner::cover(const int x0, const int y0, const int x1, const int y1) {
  // Only cells that lie completely inside [x0, x1) x [y0, y1) count as covered.
  for (int row = std::max(0, y0 / cell); row < rows; ++row) {
    const int top = row * cell;
    const int bottom = std::min(top + cell, screenHeight);
    if (top < y0) continue;
    if (bottom > y1) break;
    for (int col = std::max(0, x0 / cell); col < cols; ++col) {
      const int left = col * cell;
      const int right = std::min(left + cell, screenWidth);
      if (left < x0) continue;
      if (right > x1) break;
      const int index = row * cols + col;
      if (!covered(index)) {
        coverage[index >> 3] |= static_cast<uint8_t>(1u << (index & 7));
        --uncovered;
      }
    }
  }
}

bool CollagePlanner::next(CollageSnippet& out) {
  if (!images || chosen == 0 || snippets >= MAX_SNIPPETS) return false;
  if (uncovered == 0 && nextChosen >= chosen) return false;

  // Aim at a random still-uncovered cell so the screen fills quickly.
  const int total = cols * rows;
  int target = 0;
  if (uncovered > 0) {
    int skip = static_cast<int>(random(uncovered));
    for (target = 0; target < total; ++target) {
      if (!covered(target) && skip-- == 0) break;
    }
  } else {
    target = static_cast<int>(random(total));
  }
  const int centerX = (target % cols) * cell + static_cast<int>(random(cell));
  const int centerY = (target / cols) * cell + static_cast<int>(random(cell));

  // Large pieces first, smaller ones to fill the gaps.
  const int freePercent = uncovered * 100 / total;
  const int sizePercent = 25 + freePercent / 4 + static_cast<int>(random(20));
  const int minSide = 4 * (COLLAGE_TEAR_MAX + 5);
  // Sized from the mean side so portrait and landscape need about as many pieces (~15).
  const int base = (screenWidth + screenHeight) / 2;
  const int width = std::clamp(base * sizePercent / 100, minSide, std::max(minSide, screenWidth));
  const int height =
      std::clamp(width * (60 + static_cast<int>(random(101))) / 100, minSide, std::max(minSide, screenHeight));
  // Up to a quarter of a piece may hang over the screen edge.
  const int x = std::clamp(centerX - width / 2, -width / 4, screenWidth - width * 3 / 4);
  const int y = std::clamp(centerY - height / 2, -height / 4, screenHeight - height * 3 / 4);

  const uint16_t image = chosenImages[nextChosen < chosen ? nextChosen++ : static_cast<int>(random(chosen))];
  const int64_t imageW = static_cast<int64_t>(std::max<uint16_t>(1, images[image].width)) << 16;
  const int64_t imageH = static_cast<int64_t>(std::max<uint16_t>(1, images[image].height)) << 16;
  // Scale the image to fill the screen, zoom in up to 2x for detail, but keep the piece inside the image.
  const int64_t coverStep = std::min(imageW / screenWidth, imageH / screenHeight);
  int64_t step = coverStep * 100 / (100 + static_cast<int>(random(101)));
  step = std::clamp<int64_t>(step, 1, std::min(imageW / width, imageH / height));
  const int64_t spareX = imageW - width * step;
  const int64_t spareY = imageH - height * step;

  out.x = static_cast<int16_t>(x);
  out.y = static_cast<int16_t>(y);
  out.width = static_cast<int16_t>(width);
  out.height = static_cast<int16_t>(height);
  out.image = image;
  out.srcX = static_cast<int32_t>(spareX > 0 ? static_cast<int64_t>(random()) % (spareX + 1) : 0);
  out.srcY = static_cast<int32_t>(spareY > 0 ? static_cast<int64_t>(random()) % (spareY + 1) : 0);
  out.step = static_cast<int32_t>(step);
  out.tearSeed = random();
  out.border = static_cast<uint8_t>(3 + random(3));

  const int inset = COLLAGE_TEAR_MAX + out.border;
  cover(x + inset, y + inset, x + width - inset, y + height - inset);
  ++snippets;
  return true;
}

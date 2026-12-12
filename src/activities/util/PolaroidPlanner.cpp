#include "PolaroidPlanner.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace {
constexpr float PI = 3.14159265f;
// Classic instant print: 88 x 107 mm with a 79 mm square photo, 4.5 mm borders and a wide bottom.
constexpr float BORDER = 0.051f;
constexpr float HEIGHT = 1.216f;
// How far a print may reach past the screen edges, as shares of its bounding box that stay visible.
constexpr float MIN_VISIBLE_AXIS = 0.70f;  // across and down, each
constexpr float MIN_VISIBLE = 0.66f;       // of the whole print
constexpr float LAYOUT_CHOICE = 0.85f;     // layouts whose prints would be at least this share of the largest will do
constexpr float SIZE = 1.1f;               // prints are a little larger than their cells
constexpr float SHIFT = 0.16f;             // share of a print it may move beyond the free room of its cell
constexpr float LINE_SHIFT = 0.3f;         // share of a print a whole row or column may slide along itself
constexpr float SPREAD = 1.06f;            // the layout reaches a little past the screen
constexpr int LAYOUT_TRIES = 8;
constexpr float GOOD_COVERAGE = 0.72f;  // a layout covering this much, with no print buried, is taken at once
constexpr float MIN_DISTANCE = 0.6f;    // of two prints' centres, in print widths
constexpr int COVERAGE_CELL = 16;
constexpr float TAPE_EXTRA_DEGREES = 6.0f;
constexpr float MAX_ZOOM = 1.7f;    // the photo may show down to 1/1.7 of the picture's shorter side
constexpr float MIN_SOURCE = 0.8f;  // but never fewer source pixels than 0.8 per photo pixel by zooming

int32_t q16(const float value) { return static_cast<int32_t>(std::lround(value * 65536.0f)); }
}  // namespace

uint32_t PolaroidPlanner::random() {
  // xorshift32, as in CollagePlanner.
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

void PolaroidPlanner::clampToScreen(Polaroid& p) const {
  const auto clampAxis = [](const int centre, const int half, const int size, const float share) {
    const int low = static_cast<int>(std::ceil(static_cast<float>(half) * (2.0f * share - 1.0f)));
    const int high = size - low;
    return static_cast<int16_t>(low <= high ? std::clamp(centre, low, high) : size / 2);
  };
  const auto visible = [](const int centre, const int half, const int size) {
    return std::min(1.0f, static_cast<float>(std::min(centre, size - centre) + half) / (2.0f * half));
  };
  p.cx = clampAxis(p.cx, p.halfW, screenWidth, MIN_VISIBLE_AXIS);
  p.cy = clampAxis(p.cy, p.halfH, screenHeight, MIN_VISIBLE_AXIS);
  // In a corner both cuts add up: the smaller one gives way.
  const float visibleX = visible(p.cx, p.halfW, screenWidth);
  const float visibleY = visible(p.cy, p.halfH, screenHeight);
  if (visibleX <= visibleY) {
    p.cy = clampAxis(p.cy, p.halfH, screenHeight, std::min(1.0f, MIN_VISIBLE / visibleX));
  } else {
    p.cx = clampAxis(p.cx, p.halfW, screenWidth, std::min(1.0f, MIN_VISIBLE / visibleY));
  }
}

void PolaroidPlanner::layOut(const bool columns, const int lines) {
  const float along = static_cast<float>(columns ? screenHeight : screenWidth);
  const float across = static_cast<float>(columns ? screenWidth : screenHeight);
  const float printAlong = static_cast<float>(columns ? prints[0].height : prints[0].width);
  const float printAcross = static_cast<float>(columns ? prints[0].width : prints[0].height);

  // Prints per line: as even as possible, the longer lines chosen at random.
  uint8_t perLine[MAX_PRINTS] = {};
  std::fill(perLine, perLine + lines, static_cast<uint8_t>(count / lines));
  for (int extra = count % lines; extra > 0;) {
    const int line = static_cast<int>(random(lines));
    if (perLine[line] == count / lines) {
      ++perLine[line];
      --extra;
    }
  }

  // The prints take the places in random order, so any of them may lie on top of its neighbours.
  uint8_t order[MAX_PRINTS] = {};
  for (int i = 0; i < count; ++i) order[i] = static_cast<uint8_t>(i);
  for (int i = count - 1; i > 0; --i) std::swap(order[i], order[random(i + 1)]);

  // Each line slides along itself, and each print lies anywhere in its cell's free room plus a little more.
  const float depth = across / static_cast<float>(lines);
  const float roomAcross = std::max(0.0f, depth - printAcross) / 2.0f + SHIFT * printAcross;
  int next = 0;
  for (int line = 0; line < lines; ++line) {
    const float cell = along / static_cast<float>(perLine[line]);
    const float roomAlong = std::max(0.0f, cell - printAlong) / 2.0f + SHIFT * printAlong;
    const float slide = signedUnit() * LINE_SHIFT * std::min(cell, printAlong);
    for (int i = 0; i < perLine[line]; ++i) {
      const float a = (static_cast<float>(i) + 0.5f) * cell + slide + signedUnit() * roomAlong;
      const float b = (static_cast<float>(line) + 0.5f) * depth + signedUnit() * roomAcross;
      const int16_t spreadA = static_cast<int16_t>(along / 2.0f + (a - along / 2.0f) * SPREAD);
      const int16_t spreadB = static_cast<int16_t>(across / 2.0f + (b - across / 2.0f) * SPREAD);
      Polaroid& p = prints[order[next++]];
      p.cx = columns ? spreadB : spreadA;
      p.cy = columns ? spreadA : spreadB;
      clampToScreen(p);
    }
  }
}

float PolaroidPlanner::coverage() const {
  int covered = 0;
  int cells = 0;
  for (int y = COVERAGE_CELL / 2; y < screenHeight; y += COVERAGE_CELL) {
    for (int x = COVERAGE_CELL / 2; x < screenWidth; x += COVERAGE_CELL, ++cells) {
      covered += std::any_of(prints, prints + count, [&](const Polaroid& p) {
        return std::abs(x - p.cx) <= p.halfW && std::abs(y - p.cy) <= p.halfH;
      });
    }
  }
  return static_cast<float>(covered) / static_cast<float>(std::max(1, cells));
}

float PolaroidPlanner::closestPair() const {
  float closest = 1e9f;
  for (int i = 0; i < count; ++i) {
    for (int j = i + 1; j < count; ++j) {
      const float dx = static_cast<float>(prints[i].cx - prints[j].cx);
      const float dy = static_cast<float>(prints[i].cy - prints[j].cy);
      closest = std::min(closest, dx * dx + dy * dy);
    }
  }
  return std::sqrt(closest) / static_cast<float>(prints[0].width);
}

void PolaroidPlanner::begin(const int width, const int height, const CollageImage* list, const size_t imageCount,
                            const uint32_t seed, const PolaroidParams& settings) {
  images = list;
  screenWidth = std::max(1, width);
  screenHeight = std::max(1, height);
  state = seed ? seed : 1;
  count = 0;
  if (!list || imageCount == 0) return;

  const int minCount = std::clamp<int>(settings.minCount, 1, MAX_PRINTS);
  const int maxCount = std::clamp<int>(settings.maxCount, minCount, MAX_PRINTS);
  const int maxTilt = std::min<int>(settings.maxTiltDegrees, 45);
  const int n = minCount + static_cast<int>(random(maxCount - minCount + 1));
  const int available = static_cast<int>(std::min<size_t>(imageCount, UINT16_MAX));
  const float screenW = static_cast<float>(screenWidth);
  const float screenH = static_cast<float>(screenHeight);

  // The prints lie in loose rows or columns. Layout 0..n-1 has 1..n rows, n..2n-1 has 1..n columns.
  // Prints are no larger than the photo buffer and the screen allow.
  const float maxWidth =
      std::min(static_cast<float>(MAX_PHOTO) / (1.0f - 2.0f * BORDER), 0.8f * std::min(screenW, screenH));
  const auto printWidth = [&](const int layout) {
    const int lines = layout % n + 1;
    const int perLine = (n + lines - 1) / lines;
    const int across = layout < n ? perLine : lines;
    const int down = layout < n ? lines : perLine;
    return std::min({screenW / static_cast<float>(across), screenH / (static_cast<float>(down) * HEIGHT), maxWidth});
  };
  float largest = 0.0f;
  for (int layout = 0; layout < 2 * n; ++layout) largest = std::max(largest, printWidth(layout));
  uint8_t layouts[2 * MAX_PRINTS] = {};
  int layoutCount = 0;
  for (int layout = 0; layout < 2 * n; ++layout) {
    if (printWidth(layout) >= LAYOUT_CHOICE * largest) layouts[layoutCount++] = static_cast<uint8_t>(layout);
  }

  // All prints of a wall have the same size.
  const float w = std::max(24.0f, std::min(largest * SIZE, maxWidth));
  const int16_t border = static_cast<int16_t>(std::max(2.0f, std::round(w * BORDER)));
  const int16_t photo = static_cast<int16_t>(std::min<int>(MAX_PHOTO, static_cast<int>(w) - 2 * border));
  const int16_t frameWidth = static_cast<int16_t>(photo + 2 * border);
  const int16_t frameHeight = static_cast<int16_t>(std::round(w * HEIGHT));

  for (int i = 0; i < n; ++i) {
    Polaroid& p = prints[i];
    p = {};
    // Distinct pictures while there are enough, then repeats.
    uint16_t image = static_cast<uint16_t>(random(available));
    if (available >= n) {
      const auto taken = [&](const uint16_t candidate) {
        for (int j = 0; j < i; ++j) {
          if (prints[j].image == candidate) return true;
        }
        return false;
      };
      while (taken(image)) image = static_cast<uint16_t>((image + 1) % available);
    }
    p.image = image;
    p.seed = random();
    p.border = border;
    p.photo = photo;
    p.width = frameWidth;
    p.height = frameHeight;

    const float angle = signedUnit() * static_cast<float>(maxTilt) * PI / 180.0f;
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    p.cos16 = q16(c);
    p.sin16 = q16(s);
    p.halfW = static_cast<int16_t>(std::ceil((std::fabs(c) * p.width + std::fabs(s) * p.height) / 2.0f));
    p.halfH = static_cast<int16_t>(std::ceil((std::fabs(s) * p.width + std::fabs(c) * p.height) / 2.0f));

    const float tape = angle + signedUnit() * TAPE_EXTRA_DEGREES * PI / 180.0f;
    p.tapeCos16 = q16(std::cos(tape));
    p.tapeSin16 = q16(std::sin(tape));
    if (settings.fasteners) {
      const uint32_t roll = random(100);
      p.fastener = roll < 40 ? PolaroidFastener::Tape : roll < 75 ? PolaroidFastener::Pin : PolaroidFastener::None;
    } else {
      p.fastener = PolaroidFastener::None;
    }
  }
  count = n;

  // Of a few random layouts the first that fills the screen well without burying a print, else the best one.
  int16_t bestX[MAX_PRINTS] = {};
  int16_t bestY[MAX_PRINTS] = {};
  float bestScore = -1e9f;
  for (int attempt = 0; attempt < LAYOUT_TRIES; ++attempt) {
    const int layout = layouts[random(layoutCount)];
    layOut(layout >= n, layout % n + 1);
    const float covered = coverage();
    const float crowding = std::min(0.0f, closestPair() - MIN_DISTANCE);
    if (covered + crowding > bestScore) {
      bestScore = covered + crowding;
      for (int i = 0; i < count; ++i) {
        bestX[i] = prints[i].cx;
        bestY[i] = prints[i].cy;
      }
    }
    if (covered >= GOOD_COVERAGE && crowding >= 0.0f) break;
  }
  for (int i = 0; i < count; ++i) {
    prints[i].cx = bestX[i];
    prints[i].cy = bestY[i];
  }

  for (int i = 0; i < count; ++i) {
    CollageSnippet window{};
    region(i, 0, window);
    accept(i, window);
  }
}

void PolaroidPlanner::region(const int index, const int candidate, CollageSnippet& out) const {
  const Polaroid& p = prints[index];
  out = {};
  out.width = p.photo;
  out.height = p.photo;
  out.image = p.image;
  out.seed = p.seed;
  const CollageImage& image = images[p.image];
  const int shorter = std::max<int>(1, std::min(image.width, image.height));
  const int64_t imageW = static_cast<int64_t>(std::max<uint16_t>(1, image.width)) << 16;
  const int64_t imageH = static_cast<int64_t>(std::max<uint16_t>(1, image.height)) << 16;

  // One zoom per print, so its candidates compare fairly: the whole shorter side in about a third of the prints,
  // otherwise a closer view, but not so close that the photo turns blocky.
  const uint32_t zoomRoll = collageHash(p.seed ^ 0x5A0F3C1Du);
  const float maxZoom = std::clamp(static_cast<float>(shorter) / (MIN_SOURCE * p.photo), 1.0f, MAX_ZOOM);
  const float zoom =
      zoomRoll % 100 < 35 ? 1.0f : 1.0f + (maxZoom - 1.0f) * static_cast<float>(zoomRoll >> 16) / 65535.0f;
  const int64_t window = static_cast<int64_t>(static_cast<float>(std::min(imageW, imageH)) / zoom);
  const int64_t step = std::max<int64_t>(1, window / std::max<int16_t>(1, p.photo));
  const int64_t span = step * p.photo;

  // Candidates 0-2 centre on the thirds and middle lines of the longer side and candidate 3 anywhere, each shifted
  // at random by up to a twelfth; across, the window goes to a random line where the zoom leaves room.
  const uint32_t h = collageHash(p.seed + static_cast<uint32_t>(candidate + 1) * 0x9E3779B1u);
  const int c = std::clamp(candidate, 0, REGION_CANDIDATES - 1);
  const auto place = [&](const int64_t size, const int line, const uint32_t bits) {
    const int64_t jitter = static_cast<int64_t>(bits % 2001) - 1000;  // -1000..1000 for ±1/12
    const int64_t centre = line < 0 ? size * static_cast<int64_t>(bits % 1000) / 1000 : size * (line + 2) / 6;
    const int64_t at = centre + size * jitter / 12000 - span / 2;
    return std::clamp<int64_t>(at, 0, std::max<int64_t>(0, size - span));
  };
  const int alongLine = c < 3 ? (static_cast<int>(h % 3) + c) % 3 : -1;
  const int acrossLine = static_cast<int>((h >> 8) % 3);
  const bool wide = imageW > imageH;
  out.srcX = static_cast<int32_t>(wide ? place(imageW, alongLine, h >> 4) : place(imageW, acrossLine, h >> 12));
  out.srcY = static_cast<int32_t>(wide ? place(imageH, acrossLine, h >> 12) : place(imageH, alongLine, h >> 4));
  out.step = static_cast<int32_t>(step);
}

void PolaroidPlanner::accept(const int index, const CollageSnippet& chosen) {
  prints[index].srcX = chosen.srcX;
  prints[index].srcY = chosen.srcY;
  prints[index].step = chosen.step;
}

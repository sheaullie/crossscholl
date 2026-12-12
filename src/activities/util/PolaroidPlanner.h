#pragma once

#include <cstddef>
#include <cstdint>

#include "CollagePlanner.h"

// Plans a Polaroid wall (docs/specs/004-polaroid-wall.md): a few tilted instant prints with square photos, spread
// over a white page. Pure logic with a fixed footprint, so it can be tested on the host.
struct PolaroidParams {
  uint8_t minCount = 4;
  uint8_t maxCount = 7;
  uint8_t maxTiltDegrees = 8;
  bool fasteners = true;  // tape or a pin on most prints
};

enum class PolaroidFastener : uint8_t { None, Tape, Pin };

struct Polaroid {
  // Centre on screen and the unrotated frame: borders of `border` left, right and top, a square photo of side
  // `photo`, and the rest of `height` below it.
  int16_t cx;
  int16_t cy;
  int16_t width;
  int16_t height;
  int16_t photo;
  int16_t border;
  // Half extents of the tilted frame's bounding box.
  int16_t halfW;
  int16_t halfH;
  // Tilt as Q16 cosine and sine; screen = centre + R * local, local = R^-1 * (screen - centre).
  int32_t cos16;
  int32_t sin16;
  uint16_t image;  // index into the image list given to begin()
  // Square source window: origin in image pixels and source pixels per photo pixel, 16.16 fixed point.
  int32_t srcX;
  int32_t srcY;
  int32_t step;
  uint32_t seed;
  PolaroidFastener fastener;
  // Tape: a strip across the top edge, tilted a little more than the print.
  int32_t tapeCos16;
  int32_t tapeSin16;
};

class PolaroidPlanner {
 public:
  static constexpr int MAX_PRINTS = 12;
  // The photo buffer holds 4 bits per pixel: 256 x 256 is 32 KB.
  static constexpr int MAX_PHOTO = 256;
  static constexpr int REGION_CANDIDATES = 4;

  void begin(int screenWidth, int screenHeight, const CollageImage* images, size_t imageCount, uint32_t seed,
             const PolaroidParams& params = {});

  int size() const { return count; }
  const Polaroid& at(int index) const { return prints[index]; }

  // Candidate square window `candidate` of print `index`, as a snippet of photo x photo pixels so it can be
  // measured like a collage snippet. Each print has its own random zoom (often the whole shorter side, otherwise
  // closer); the candidates lie near the thirds and middle lines in random order, the last one anywhere.
  void region(int index, int candidate, CollageSnippet& out) const;
  // Commits the window the renderer picked.
  void accept(int index, const CollageSnippet& chosen);

 private:
  uint32_t random();
  uint32_t random(uint32_t bound) { return bound ? random() % bound : 0; }
  float unit() { return static_cast<float>(random() >> 8) * (1.0f / 16777216.0f); }
  float signedUnit() { return 2.0f * unit() - 1.0f; }
  // Keeps most of the print on screen (it may reach past the edges a little).
  void clampToScreen(Polaroid& p) const;
  // Places all prints at random in `lines` loose rows or columns.
  void layOut(bool columns, int lines);
  // Share of the screen inside some print's bounding box.
  float coverage() const;
  // Distance of the two closest print centres, in print widths.
  float closestPair() const;

  const CollageImage* images = nullptr;
  int screenWidth = 0;
  int screenHeight = 0;
  uint32_t state = 1;
  int count = 0;
  Polaroid prints[MAX_PRINTS] = {};
};

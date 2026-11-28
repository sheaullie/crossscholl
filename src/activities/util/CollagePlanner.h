#pragma once

#include <cstddef>
#include <cstdint>

// Plans the paper snippets of one art-mode collage: where each goes, which image region it shows and
// how its torn edge runs. Pure logic with a fixed footprint, so it can be tested on the host.
struct CollageImage {
  uint16_t width;
  uint16_t height;
};

struct CollageSnippet {
  // Destination rectangle in screen pixels; may reach past the screen edges.
  int16_t x;
  int16_t y;
  int16_t width;
  int16_t height;
  uint16_t image;  // index into the image list given to begin()
  // Source origin in image pixels and source pixels per screen pixel, all 16.16 fixed point
  // (the ESP32-C3 has no FPU).
  int32_t srcX;
  int32_t srcY;
  int32_t step;
  uint32_t tearSeed;
  uint8_t border;  // white paper margin inside the torn edge
};

// Deepest a torn edge cuts into its snippet.
inline constexpr int COLLAGE_TEAR_MAX = 7;

// How far the torn edge `edge` (0 left, 1 right, 2 top, 3 bottom) cuts in at position `pos` along it.
// Adjacent 4 px steps are blended so the edge looks ripped rather than stepped.
inline int collageTear(const uint32_t seed, const int edge, const int pos) {
  const auto at = [seed, edge](const uint32_t i) {
    uint32_t h = (seed ^ (static_cast<uint32_t>(edge) * 0x85EBCA6Bu)) + i * 0x9E3779B1u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return static_cast<int>(h & COLLAGE_TEAR_MAX);
  };
  const uint32_t i = static_cast<uint32_t>(pos) >> 2;
  const int r = pos & 3;
  return (at(i) * (4 - r) + at(i + 1) * r) / 4;
}

class CollagePlanner {
 public:
  static constexpr int MIN_IMAGES = 3;
  static constexpr int MAX_IMAGES = 10;
  static constexpr int MAX_SNIPPETS = 40;
  static constexpr int CELL = 16;
  static constexpr int MAX_CELLS = 4096;  // up to 1024 x 1024 px of screen

  // Starts a new collage. `images` must stay valid until the collage is done.
  void begin(int screenWidth, int screenHeight, const CollageImage* images, size_t imageCount, uint32_t seed);
  // The next snippet, or false once the screen is covered and every chosen image has been used.
  bool next(CollageSnippet& out);

  int chosenCount() const { return chosen; }
  int snippetCount() const { return snippets; }
  int uncoveredCells() const { return uncovered; }

 private:
  uint32_t random();
  uint32_t random(uint32_t bound) { return bound ? random() % bound : 0; }
  bool covered(int cell) const { return (coverage[cell >> 3] >> (cell & 7)) & 1; }
  void cover(int x0, int y0, int x1, int y1);

  const CollageImage* images = nullptr;
  int screenWidth = 0;
  int screenHeight = 0;
  int cell = CELL;  // grows on screens too large for MAX_CELLS
  int cols = 0;
  int rows = 0;
  int uncovered = 0;
  int snippets = 0;
  uint32_t state = 1;
  uint16_t chosenImages[MAX_IMAGES] = {};
  int chosen = 0;
  int nextChosen = 0;
  uint8_t coverage[MAX_CELLS / 8] = {};
};

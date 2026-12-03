#pragma once

#include <cstddef>
#include <cstdint>

// Plans an art-mode collage up front: a few large "hero" snippets near the golden-section points,
// power-law sized pieces spread by a low-frequency noise field and a short repulsion pass, then fillers until
// about 90 % of the screen is covered. About half the pieces lie below the heroes, the rest on top. Pure logic
// with a fixed footprint, so it can be tested on the host.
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
  // (the ESP32-C3 has no FPU). Filled by region().
  int32_t srcX;
  int32_t srcY;
  int32_t step;
  uint32_t seed;   // torn edge, paper margins and source regions
  uint8_t border;  // base white paper margin inside the torn edge
  bool whole;      // a hero: shows its whole picture, scaled to fill the piece (only the overhang is cut)
};

// Deepest a torn edge cuts into its snippet.
inline constexpr int COLLAGE_TEAR_MAX = 7;
// Offset of the drop shadow below and right of each snippet.
inline constexpr int COLLAGE_SHADOW = 3;

inline uint32_t collageHash(uint32_t h) {
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return h;
}

// How far the torn edge `edge` (0 left, 1 right, 2 top, 3 bottom) cuts in at position `pos` along it.
// Adjacent 4 px steps are blended so the edge looks ripped rather than stepped.
inline int collageTear(const uint32_t seed, const int edge, const int pos) {
  const auto at = [seed, edge](const uint32_t i) {
    return static_cast<int>(collageHash((seed ^ (static_cast<uint32_t>(edge) * 0x85EBCA6Bu)) + i * 0x9E3779B1u) &
                            COLLAGE_TEAR_MAX);
  };
  const uint32_t i = static_cast<uint32_t>(pos) >> 2;
  const int r = pos & 3;
  return (at(i) * (4 - r) + at(i + 1) * r) / 4;
}

// White paper margin of one edge: the snippet's base margin plus up to 2 px per edge.
inline int collageMargin(const CollageSnippet& s, const int edge) {
  return s.border + static_cast<int>((s.seed >> (8 + 2 * edge)) % 3);
}

// The tunable look of a collage (Picture show menu); out-of-range values are clamped by begin().
struct CollageParams {
  uint8_t minImages = 4;
  uint8_t maxImages = 9;
  uint8_t heroes = 0;           // 0: two or three at random
  uint8_t pieces = 12;          // medium pieces, give or take one
  uint8_t coverPercent = 90;    // share of the screen the paper covers; the rest shows what was there
  uint8_t belowPercent = 50;    // share of the other pieces laid below the heroes
  uint8_t protectPercent = 75;  // chance that a hero keeps its core free
  uint16_t maxZoomPercent = 200;
};

class CollagePlanner {
 public:
  static constexpr int MAX_IMAGES = 12;
  static constexpr int MAX_HEROES = 4;
  static constexpr int MAX_SNIPPETS = 48;  // ~15 on average; the headroom covers rare scattered layouts
  static constexpr int REGION_CANDIDATES = 4;
  static constexpr int CELL = 16;
  static constexpr int MAX_CELLS = 4096;  // up to 1024 x 1024 px of screen

  // Plans a new collage. `images` must stay valid until the collage is done.
  void begin(int screenWidth, int screenHeight, const CollageImage* images, size_t imageCount, uint32_t seed,
             const CollageParams& params = {});

  // Snippets in drawing order (see heroStart()).
  int size() const { return count; }
  const CollageSnippet& at(int index) const { return snippets[index]; }
  // Small pieces may share one display refresh.
  bool isSmall(int index) const;

  // Candidate source region `candidate` (0..REGION_CANDIDATES-1) of snippet `index` into srcX/srcY/step.
  // Windows centre where subjects usually are: down, candidate 0 on the upper thirds line (a head, the
  // mountain), 1 on the middle, 2 on the lower thirds line (boots, the village), the last anywhere; across,
  // mostly on the middle, else on a thirds line or anywhere. A hero shows its whole picture scaled to fill it.
  // The renderer picks the candidate with the most detail.
  void region(int index, int candidate, CollageSnippet& out) const;
  // How much (0..1000) of `region` an accepted snippet of the same image already shows.
  int repeatPermille(int index, const CollageSnippet& region) const;
  // Commits the region the renderer picked and the mean brightness it measured there.
  void accept(int index, const CollageSnippet& chosen, uint8_t brightness);
  // Area-weighted mean brightness of accepted snippets near `index`, or -1 when none is near.
  int neighbourBrightness(int index) const;

  int chosenCount() const { return chosen; }
  // Drawing order: pieces below the heroes, the heroes from heroStart() on, then pieces on top.
  int heroStart() const { return firstHero; }
  int heroCount() const { return heroes; }
  int cellCount() const { return cols * rows; }
  // Fraction (0..1000) of the heroes' protected cores later snippets lie on.
  int coveredCorePermille() const;
  int uncoveredCells() const { return uncovered; }

 private:
  struct Piece {
    float cx;
    float cy;
    float w;
    float h;
    float mass;
    bool hero;
    bool shielded;   // a hero whose core the other pieces keep off
    uint16_t image;  // a hero's picture, chosen first so the piece can take its shape
    bool whole;      // the hero that shows (nearly) its whole picture
  };

  uint32_t random();
  uint32_t random(uint32_t bound) { return bound ? random() % bound : 0; }
  float unit() { return static_cast<float>(random() >> 8) * (1.0f / 16777216.0f); }
  int noise(int x, int y) const;
  bool covered(int cell) const { return (coverage[cell >> 3] >> (cell & 7)) & 1; }
  void cover(const CollageSnippet& s);
  int coverGain(int x, int y, int w, int h) const;
  void markCore(const Piece& hero);
  void layer();
  void relax(Piece* pieces, int pieceCount);
  void add(int x, int y, int w, int h, uint16_t image, bool whole = false);
  void addFillers();

  const CollageImage* images = nullptr;
  int screenWidth = 0;
  int screenHeight = 0;
  int base = 0;     // mean screen side, the size reference
  int cell = CELL;  // grows on screens too large for MAX_CELLS
  int cols = 0;
  int rows = 0;
  int uncovered = 0;
  uint32_t state = 1;
  uint32_t noiseSeed = 0;
  uint16_t chosenImages[MAX_IMAGES] = {};
  CollageParams params;
  int chosen = 0;
  int nextChosen = 0;
  int count = 0;
  int heroes = 0;
  int firstHero = 0;
  int smallArea = 0;
  CollageSnippet snippets[MAX_SNIPPETS] = {};
  int16_t brightness[MAX_SNIPPETS] = {};  // -1 until accept(): also marks the snippets with a chosen region
  uint8_t coverage[MAX_CELLS / 8] = {};
  // Cells of the heroes' cores, where their subject usually is: other pieces keep off them.
  uint8_t core[MAX_CELLS / 8] = {};
  // Protected cores as left, right, top, bottom in screen pixels.
  float cores[4][4] = {};
  int coreCount = 0;
};

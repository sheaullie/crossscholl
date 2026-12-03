#include "CollagePlanner.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
// Golden-section points: heroes gather here.
constexpr float GOLDEN[4][2] = {{0.382f, 0.382f}, {0.618f, 0.382f}, {0.382f, 0.618f}, {0.618f, 0.618f}};
constexpr int RELAX_STEPS = 60;
constexpr int PLACEMENT_CANDIDATES = 8;
}  // namespace

uint32_t CollagePlanner::random() {
  // xorshift32: cheap, and good enough to scatter paper.
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

int CollagePlanner::noise(const int x, const int y) const {
  // Low-frequency value noise, 0..255: about two cells across the shorter side.
  const int lattice = std::max(1, base / 2);
  const int ix = std::max(0, x) / lattice;
  const int iy = std::max(0, y) / lattice;
  const int fx = (std::max(0, x) % lattice) * 256 / lattice;
  const int fy = (std::max(0, y) % lattice) * 256 / lattice;
  const auto corner = [this](const int cx, const int cy) {
    return static_cast<int>(
        collageHash(noiseSeed ^ (static_cast<uint32_t>(cx) * 73856093u) ^ (static_cast<uint32_t>(cy) * 19349663u)) &
        255);
  };
  const auto smooth = [](const int t) { return (t * t * (768 - 2 * t)) >> 16; };  // smoothstep, 0..256
  const int sx = smooth(fx);
  const int sy = smooth(fy);
  const int top = corner(ix, iy) + ((corner(ix + 1, iy) - corner(ix, iy)) * sx >> 8);
  const int bottom = corner(ix, iy + 1) + ((corner(ix + 1, iy + 1) - corner(ix, iy + 1)) * sx >> 8);
  return top + ((bottom - top) * sy >> 8);
}

void CollagePlanner::begin(const int width, const int height, const CollageImage* list, const size_t imageCount,
                           const uint32_t seed, const CollageParams& settings) {
  images = list;
  params = settings;
  params.minImages = std::clamp<uint8_t>(params.minImages, 1, MAX_IMAGES);
  params.maxImages = std::clamp<uint8_t>(params.maxImages, params.minImages, MAX_IMAGES);
  params.heroes = std::min<uint8_t>(params.heroes, MAX_HEROES);
  params.pieces = std::clamp<uint8_t>(params.pieces, 1, MAX_SNIPPETS / 2);
  params.coverPercent = std::clamp<uint8_t>(params.coverPercent, 50, 100);
  params.belowPercent = std::min<uint8_t>(params.belowPercent, 100);
  params.protectPercent = std::min<uint8_t>(params.protectPercent, 100);
  params.maxZoomPercent = std::clamp<uint16_t>(params.maxZoomPercent, 100, 400);
  screenWidth = std::max(1, width);
  screenHeight = std::max(1, height);
  base = (screenWidth + screenHeight) / 2;
  smallArea = base * base * 6 / 100;
  cell = CELL;
  while (((screenWidth + cell - 1) / cell) * ((screenHeight + cell - 1) / cell) > MAX_CELLS) cell *= 2;
  cols = (screenWidth + cell - 1) / cell;
  rows = (screenHeight + cell - 1) / cell;
  uncovered = cols * rows;
  std::memset(coverage, 0, sizeof(coverage));
  std::memset(core, 0, sizeof(core));
  std::fill(brightness, brightness + MAX_SNIPPETS, static_cast<int16_t>(-1));
  count = 0;
  heroes = 0;
  firstHero = 0;
  coreCount = 0;
  state = seed ? seed : 1;
  noiseSeed = random();
  nextChosen = 0;
  chosen = 0;
  if (!list || imageCount == 0) return;

  const int available = static_cast<int>(std::min<size_t>(imageCount, UINT16_MAX));
  chosen = params.minImages + static_cast<int>(random(params.maxImages - params.minImages + 1));
  for (int i = 0; i < chosen; ++i) {
    if (available < chosen) {
      // Too few images: use each once, then repeat them with other regions.
      chosenImages[i] = static_cast<uint16_t>(i < available ? i : random(available));
      continue;
    }
    // Distinct picks: step past images already taken.
    uint16_t pick = static_cast<uint16_t>(random(available));
    while (std::find(chosenImages, chosenImages + i, pick) != chosenImages + i) {
      pick = static_cast<uint16_t>((pick + 1) % available);
    }
    chosenImages[i] = pick;
  }

  Piece pieces[MAX_SNIPPETS];
  int pieceCount = 0;
  const float screenW = static_cast<float>(screenWidth);
  const float screenH = static_cast<float>(screenHeight);

  // Heroes: two or three large pieces near distinct golden-section points. In most collages one of them shows
  // (nearly) its whole picture and takes the picture's shape (within 0.6..1.6 height per width) at about the
  // same area; the others show a part, like the smaller pieces.
  int points[4] = {0, 1, 2, 3};
  for (int i = 3; i > 0; --i) std::swap(points[i], points[random(i + 1)]);
  const int heroTotal = params.heroes ? params.heroes : 2 + static_cast<int>(random(2));
  const int wholeHero = random(100) < 70 ? static_cast<int>(random(heroTotal)) : -1;
  for (int i = 0; i < heroTotal; ++i) {
    const float side = static_cast<float>(base) * (0.44f + 0.18f * unit());
    const uint16_t image = chosenImages[nextChosen < chosen ? nextChosen++ : static_cast<int>(random(chosen))];
    const bool whole = i == wholeHero;
    const float aspect = whole ? std::clamp(static_cast<float>(std::max<uint16_t>(1, images[image].height)) /
                                                static_cast<float>(std::max<uint16_t>(1, images[image].width)),
                                            0.6f, 1.6f)
                               : 0.75f + 0.5f * unit();
    Piece& p = pieces[pieceCount++];
    p.image = image;
    p.whole = whole;
    p.w = std::min(side / std::sqrt(aspect), screenW);
    p.h = std::min(side * std::sqrt(aspect), screenH);
    p.cx = GOLDEN[points[i]][0] * screenW + (unit() - 0.5f) * 0.10f * screenW;
    p.cy = GOLDEN[points[i]][1] * screenH + (unit() - 0.5f) * 0.10f * screenH;
    p.mass = p.w * p.h * 3.0f;
    p.hero = true;
    // Most heroes keep their core free; now and then one may be covered.
    p.shielded = static_cast<int>(random(100)) < params.protectPercent;
  }

  // Pieces: power-law sizes (many small, few large), placed where they are farthest from the others;
  // the noise field makes some regions busier (smaller pieces) and others calmer.
  const int extra = std::max(0, params.pieces - 1 + static_cast<int>(random(3)));
  for (int i = 0; i < extra && pieceCount < MAX_SNIPPETS; ++i) {
    float bestX = 0;
    float bestY = 0;
    float bestScore = -1;
    for (int c = 0; c < PLACEMENT_CANDIDATES; ++c) {
      const float x = unit() * screenW;
      const float y = unit() * screenH;
      float score = 1e9f;
      for (int j = 0; j < pieceCount; ++j) {
        const float dx = x - pieces[j].cx;
        const float dy = y - pieces[j].cy;
        const float reach = (pieces[j].w + pieces[j].h) * 0.25f;
        score = std::min(score, (dx * dx + dy * dy) / (reach * reach));
      }
      if (score > bestScore) {
        bestScore = score;
        bestX = x;
        bestY = y;
      }
    }
    const float u = unit();
    const float sizeFactor = u * u * std::sqrt(u);  // u^2.5
    const float busy = static_cast<float>(noise(static_cast<int>(bestX), static_cast<int>(bestY))) / 255.0f;
    const float side = static_cast<float>(base) * (0.20f + 0.38f * sizeFactor) * (1.2f - 0.4f * busy);
    const float aspect = 0.65f + 0.85f * unit();
    Piece& p = pieces[pieceCount++];
    p.w = std::min(side, screenW);
    p.h = std::min(side * aspect, screenH);
    p.cx = bestX;
    p.cy = bestY;
    p.mass = p.w * p.h;
    p.hero = false;
    p.shielded = false;
    p.image = 0;
    p.whole = false;
  }

  relax(pieces, pieceCount);
  for (int i = 0; i < pieceCount; ++i) {
    if (pieces[i].shielded) markCore(pieces[i]);
  }
  heroes = heroTotal;

  // Heroes first and the rest from large to small; layer() then moves about half of the rest below the heroes.
  std::sort(pieces, pieces + pieceCount, [](const Piece& a, const Piece& b) {
    if (a.hero != b.hero) return a.hero;
    return a.w * a.h > b.w * b.h;
  });
  for (int i = 0; i < pieceCount; ++i) {
    const Piece& p = pieces[i];
    const int w = std::max(1, static_cast<int>(p.w));
    const int h = std::max(1, static_cast<int>(p.h));
    const uint16_t image =
        p.hero ? p.image : chosenImages[nextChosen < chosen ? nextChosen++ : static_cast<int>(random(chosen))];
    add(static_cast<int>(p.cx) - w / 2, static_cast<int>(p.cy) - h / 2, w, h, image, p.whole);
  }
  addFillers();
  layer();
}

void CollagePlanner::relax(Piece* pieces, const int pieceCount) {
  // Pieces push each other apart until they overlap only a little; heavy pieces barely move.
  for (int step = 0; step < RELAX_STEPS; ++step) {
    for (int i = 0; i < pieceCount; ++i) {
      for (int j = i + 1; j < pieceCount; ++j) {
        Piece& a = pieces[i];
        Piece& b = pieces[j];
        float dx = b.cx - a.cx;
        float dy = b.cy - a.cy;
        const float minDistance = ((a.w + a.h) + (b.w + b.h)) * 0.25f * 0.75f;
        const float distanceSquared = dx * dx + dy * dy;
        if (distanceSquared >= minDistance * minDistance) continue;
        float distance = std::sqrt(distanceSquared);
        if (distance < 1.0f) {
          dx = 1.0f;
          dy = 0.0f;
          distance = 1.0f;
        }
        const float push = (minDistance - distance) * 0.5f / distance;
        const float total = a.mass + b.mass;
        a.cx -= dx * push * (b.mass / total);
        a.cy -= dy * push * (b.mass / total);
        b.cx += dx * push * (a.mass / total);
        b.cy += dy * push * (a.mass / total);
      }
    }
    // Nudge other pieces out of each protected core along the shorter way; the hero stays put. Gently: layer()
    // puts pieces that still reach in below the hero.
    for (int h = 0; h < pieceCount; ++h) {
      if (!pieces[h].shielded) continue;
      const Piece& hero = pieces[h];
      const float coreLeft = hero.cx - hero.w / 6.0f;
      const float coreRight = hero.cx + hero.w / 6.0f;
      const float coreTop = hero.cy - hero.h / 2.0f;
      const float coreBottom = hero.cy + hero.h / 6.0f;
      for (int i = 0; i < pieceCount; ++i) {
        Piece& p = pieces[i];
        if (p.hero) continue;
        const float overlapX = std::min(p.cx + p.w / 2, coreRight) - std::max(p.cx - p.w / 2, coreLeft);
        const float overlapY = std::min(p.cy + p.h / 2, coreBottom) - std::max(p.cy - p.h / 2, coreTop);
        if (overlapX <= 0 || overlapY <= 0) continue;
        if (overlapX < overlapY) {
          p.cx += (p.cx < hero.cx ? -overlapX : overlapX) * 0.25f;
        } else {
          p.cy += (p.cy < (coreTop + coreBottom) / 2 ? -overlapY : overlapY) * 0.25f;
        }
      }
    }
    // Keep at least three quarters of every piece on screen.
    for (int i = 0; i < pieceCount; ++i) {
      Piece& p = pieces[i];
      p.cx = std::clamp(p.cx, p.w * 0.25f, std::max(p.w * 0.25f, static_cast<float>(screenWidth) - p.w * 0.25f));
      p.cy = std::clamp(p.cy, p.h * 0.25f, std::max(p.h * 0.25f, static_cast<float>(screenHeight) - p.h * 0.25f));
    }
  }
}

void CollagePlanner::add(const int x, const int y, const int w, const int h, const uint16_t image, const bool whole) {
  if (count >= MAX_SNIPPETS) return;
  CollageSnippet& s = snippets[count];
  s.width = static_cast<int16_t>(std::clamp(w, 1, screenWidth));
  s.height = static_cast<int16_t>(std::clamp(h, 1, screenHeight));
  // Up to a quarter of a piece may hang over the screen edge.
  s.x = static_cast<int16_t>(std::clamp(x, -s.width / 4, screenWidth - s.width * 3 / 4));
  s.y = static_cast<int16_t>(std::clamp(y, -s.height / 4, screenHeight - s.height * 3 / 4));
  s.image = image;
  s.whole = whole;
  s.seed = random();
  s.border = static_cast<uint8_t>(3 + random(2));
  s.srcX = 0;
  s.srcY = 0;
  s.step = 1 << 16;
  region(count, 0, s);
  cover(s);
  ++count;
}

void CollagePlanner::addFillers() {
  // Pieces for the larger gaps until about coverPercent of the screen is covered: of four tries aimed at
  // random uncovered cells, take the one that covers most. The rest stays open (the last collage or white).
  constexpr int TRIES = 4;
  const int total = cols * rows;
  while (uncovered * 100 > total * (100 - params.coverPercent) && count < MAX_SNIPPETS) {
    int bestX = 0;
    int bestY = 0;
    int bestW = 1;
    int bestH = 1;
    int bestGain = -1;
    for (int t = 0; t < TRIES; ++t) {
      int skip = static_cast<int>(random(uncovered));
      int target = 0;
      for (target = 0; target < total; ++target) {
        if (!covered(target) && skip-- == 0) break;
      }
      const int w = base * (20 + static_cast<int>(random(15))) / 100;
      const int h = w * (70 + static_cast<int>(random(71))) / 100;
      const int x = (target % cols) * cell + static_cast<int>(random(cell)) - w / 2;
      const int y = (target / cols) * cell + static_cast<int>(random(cell)) - h / 2;
      const int gain = coverGain(x, y, w, h);
      if (gain > bestGain) {
        bestGain = gain;
        bestX = x;
        bestY = y;
        bestW = w;
        bestH = h;
      }
    }
    add(bestX, bestY, bestW, bestH, chosenImages[random(chosen)]);
  }
}

void CollagePlanner::layer() {
  // Drawing order: about half of the other pieces below the heroes, the rest on top. Pieces reaching into a
  // protected core always go below, then pieces touching any hero, so the paper on top mostly lies in the
  // open or overlaps a hero only at its edge.
  constexpr uint8_t BELOW = 0;
  constexpr uint8_t HERO = 1;
  constexpr uint8_t ABOVE = 2;
  uint8_t layerOf[MAX_SNIPPETS];
  const auto overlaps = [](const CollageSnippet& s, const float left, const float right, const float top,
                           const float bottom) {
    return s.x < right && s.x + s.width > left && s.y < bottom && s.y + s.height > top;
  };
  const auto reachesCore = [&](const CollageSnippet& s) {
    for (int c = 0; c < coreCount; ++c) {
      if (overlaps(s, cores[c][0], cores[c][1], cores[c][2], cores[c][3])) return true;
    }
    return false;
  };
  const auto touchesHero = [&](const CollageSnippet& s) {
    for (int h = 0; h < heroes; ++h) {
      const CollageSnippet& hero = snippets[h];
      if (overlaps(s, hero.x, hero.x + hero.width, hero.y, hero.y + hero.height)) return true;
    }
    return false;
  };
  const int below = ((count - heroes) * params.belowPercent + 50) / 100;
  int placed = 0;
  for (int i = 0; i < count; ++i) {
    layerOf[i] = i < heroes ? HERO : ABOVE;
    if (i >= heroes && reachesCore(snippets[i])) {
      layerOf[i] = BELOW;
      ++placed;
    }
  }
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = heroes; i < count && placed < below; ++i) {
      if (layerOf[i] == ABOVE && (pass == 1 || touchesHero(snippets[i]))) {
        layerOf[i] = BELOW;
        ++placed;
      }
    }
  }
  // Stable insertion sort by layer; within a layer the order stays large to small.
  for (int i = 1; i < count; ++i) {
    const CollageSnippet snippet = snippets[i];
    const uint8_t key = layerOf[i];
    int j = i - 1;
    while (j >= 0 && layerOf[j] > key) {
      snippets[j + 1] = snippets[j];
      layerOf[j + 1] = layerOf[j];
      --j;
    }
    snippets[j + 1] = snippet;
    layerOf[j + 1] = key;
  }
  firstHero = placed;
}

namespace {
// Calls visit(index) for each coverage cell completely inside [x0, x1) x [y0, y1).
template <typename Visit>
void forCellsInside(const int x0, const int y0, const int x1, const int y1, const int cell, const int cols,
                    const int rows, const int screenWidth, const int screenHeight, Visit visit) {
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
      visit(row * cols + col);
    }
  }
}
// Cells count as covered only inside the deepest tear and the widest paper margin.
int coverInset(const int border) { return COLLAGE_TEAR_MAX + border + 2; }
}  // namespace

int CollagePlanner::coverGain(int x, int y, int w, int h) const {
  // Same clamping as add(), with the widest base margin.
  w = std::clamp(w, 1, screenWidth);
  h = std::clamp(h, 1, screenHeight);
  x = std::clamp(x, -w / 4, screenWidth - w * 3 / 4);
  y = std::clamp(y, -h / 4, screenHeight - h * 3 / 4);
  const int inset = coverInset(4);
  int gain = 0;
  forCellsInside(x + inset, y + inset, x + w - inset, y + h - inset, cell, cols, rows, screenWidth, screenHeight,
                 [&](const int index) { gain += covered(index) ? 0 : 1; });
  return gain;
}

namespace {
// Range of cells a rectangle touches, clamped to the grid; empty when first > last.
void cellSpan(const int from, const int length, const int cell, const int limit, int& first, int& last) {
  first = std::max(0, from >= 0 ? from / cell : 0);
  last = std::min(limit - 1, (from + length - 1) / cell);
}
}  // namespace

void CollagePlanner::markCore(const Piece& hero) {
  if (coreCount < 4) {
    float* c = cores[coreCount++];
    c[0] = hero.cx - hero.w / 6;
    c[1] = hero.cx + hero.w / 6;
    c[2] = hero.cy - hero.h / 2;
    c[3] = hero.cy + hero.h / 6;
  }
  int c0, c1, r0, r1;
  cellSpan(static_cast<int>(hero.cx - hero.w / 6), static_cast<int>(hero.w / 3), cell, cols, c0, c1);
  cellSpan(static_cast<int>(hero.cy - hero.h / 2), static_cast<int>(hero.h * 2 / 3), cell, rows, r0, r1);
  for (int r = r0; r <= r1; ++r) {
    for (int c = c0; c <= c1; ++c) core[(r * cols + c) >> 3] |= static_cast<uint8_t>(1u << ((r * cols + c) & 7));
  }
}

int CollagePlanner::coveredCorePermille() const {
  int cells = 0;
  int hidden = 0;
  for (int index = 0; index < cols * rows; ++index) {
    if (!((core[index >> 3] >> (index & 7)) & 1)) continue;
    ++cells;
    const int left = (index % cols) * cell;
    const int top = (index / cols) * cell;
    for (int i = firstHero + heroes; i < count; ++i) {
      const CollageSnippet& s = snippets[i];
      if (s.x < left + cell && s.x + s.width > left && s.y < top + cell && s.y + s.height > top) {
        ++hidden;
        break;
      }
    }
  }
  return cells ? hidden * 1000 / cells : 0;
}

void CollagePlanner::cover(const CollageSnippet& s) {
  const int inset = coverInset(s.border);
  forCellsInside(s.x + inset, s.y + inset, s.x + s.width - inset, s.y + s.height - inset, cell, cols, rows, screenWidth,
                 screenHeight, [this](const int index) {
                   if (covered(index)) return;
                   coverage[index >> 3] |= static_cast<uint8_t>(1u << (index & 7));
                   --uncovered;
                 });
}

bool CollagePlanner::isSmall(const int index) const {
  const CollageSnippet& s = snippets[index];
  return s.width * s.height < smallArea;
}

void CollagePlanner::region(const int index, const int candidate, CollageSnippet& out) const {
  const CollageSnippet& s = snippets[index];
  out = s;
  uint32_t r = collageHash(s.seed ^ (static_cast<uint32_t>(candidate + 1) * 0x9E3779B9u));
  const auto next = [&r]() {
    r = collageHash(r + 0x6D2B79F5u);
    return r;
  };
  const int64_t imageW = static_cast<int64_t>(std::max<uint16_t>(1, images[s.image].width)) << 16;
  const int64_t imageH = static_cast<int64_t>(std::max<uint16_t>(1, images[s.image].height)) << 16;
  // The largest step that keeps the piece inside the image: the whole picture scaled to fill the piece.
  const int64_t fillStep = std::max<int64_t>(1, std::min(imageW / s.width, imageH / s.height));
  int64_t step;
  if (s.whole) {
    // Nearly the whole picture: 85..100 % of it across the tighter axis.
    step = std::max<int64_t>(1, fillStep * (85 + static_cast<int>(next() % 16)) / 100);
  } else {
    // Relative to the picture scaled to fill the screen: from a bit smaller (0.7x, more of the picture) up to
    // the maximum zoom for detail, but keep the piece inside the image.
    const int64_t coverStep = std::min(imageW / screenWidth, imageH / screenHeight);
    step = coverStep * 100 / (70 + static_cast<int>(next() % (params.maxZoomPercent - 69u)));
    step = std::clamp<int64_t>(step, 1, fillStep);
  }
  const int64_t spanX = s.width * step;
  const int64_t spanY = s.height * step;
  // Window origin on one axis: centred on the line at `sixths`/6 of the image (2 upper/left third, 3 middle,
  // 4 lower/right third) give or take 1/16 of the image, or anywhere (0); always inside the image.
  const auto place = [&next](const int sixths, const int64_t size, const int64_t span) -> int64_t {
    const int64_t room = size - span;
    if (room <= 0) return 0;
    if (sixths == 0) return static_cast<int64_t>(next()) % (room + 1);
    const int64_t jitter = static_cast<int64_t>(next()) % (size / 8 + 1) - size / 16;
    return std::clamp<int64_t>(size * sixths / 6 + jitter - span / 2, 0, room);
  };
  // Down: one line per candidate (upper third, middle, lower third), the last anywhere. Across: mostly the
  // middle, else a thirds line or anywhere.
  constexpr int DOWN[REGION_CANDIDATES] = {2, 3, 4, 0};
  constexpr int ACROSS[5] = {3, 3, 2, 4, 0};
  const int down = DOWN[std::clamp(candidate, 0, REGION_CANDIDATES - 1)];
  const int across = ACROSS[next() % 5];
  out.srcX = static_cast<int32_t>(place(across, imageW, spanX));
  out.srcY = static_cast<int32_t>(place(down, imageH, spanY));
  out.step = static_cast<int32_t>(step);
}

int CollagePlanner::repeatPermille(const int index, const CollageSnippet& region) const {
  // In image pixels (16.16): the share of the region another snippet of the same image already shows.
  const int64_t left = region.srcX;
  const int64_t top = region.srcY;
  const int64_t right = left + static_cast<int64_t>(region.width) * region.step;
  const int64_t bottom = top + static_cast<int64_t>(region.height) * region.step;
  const int64_t area = ((right - left) >> 8) * ((bottom - top) >> 8);
  if (area <= 0) return 0;
  int worst = 0;
  for (int j = 0; j < count; ++j) {
    const CollageSnippet& o = snippets[j];
    if (j == index || brightness[j] < 0 || o.image != snippets[index].image) continue;
    const int64_t w =
        std::min(right, o.srcX + static_cast<int64_t>(o.width) * o.step) - std::max(left, int64_t{o.srcX});
    const int64_t h =
        std::min(bottom, o.srcY + static_cast<int64_t>(o.height) * o.step) - std::max(top, int64_t{o.srcY});
    if (w <= 0 || h <= 0) continue;
    worst = std::max(worst, static_cast<int>(((w >> 8) * (h >> 8)) * 1000 / area));
  }
  return worst;
}

void CollagePlanner::accept(const int index, const CollageSnippet& picked, const uint8_t value) {
  snippets[index].srcX = picked.srcX;
  snippets[index].srcY = picked.srcY;
  snippets[index].step = picked.step;
  brightness[index] = value;
}

int CollagePlanner::neighbourBrightness(const int index) const {
  const CollageSnippet& s = snippets[index];
  const int cx = s.x + s.width / 2;
  const int cy = s.y + s.height / 2;
  int64_t sum = 0;
  int64_t weight = 0;
  for (int j = 0; j < count; ++j) {
    if (j == index || brightness[j] < 0) continue;
    const CollageSnippet& o = snippets[j];
    const int dx = o.x + o.width / 2 - cx;
    const int dy = o.y + o.height / 2 - cy;
    const int reach = (s.width + s.height + o.width + o.height) * 3 / 10;  // 1.2 x the mean radii
    if (dx * dx + dy * dy > reach * reach) continue;
    const int64_t area = static_cast<int64_t>(o.width) * o.height;
    sum += area * brightness[j];
    weight += area;
  }
  return weight ? static_cast<int>(sum / weight) : -1;
}

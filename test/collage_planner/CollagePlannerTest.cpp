#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <utility>
#include <vector>

#include "CollagePlanner.h"

namespace {

const std::vector<CollageImage> kImages = {{480, 800},  {1200, 1600}, {800, 480},  {300, 300},
                                           {2048, 900}, {640, 640},   {480, 2000}, {1024, 768},
                                           {64, 64},    {1600, 1200}, {500, 700},  {900, 1200}};
const std::pair<int, int> kScreens[] = {{480, 800}, {800, 480}, {528, 792}};

void expectSourceInside(const CollageSnippet& s, const std::vector<CollageImage>& images, const uint32_t seed) {
  ASSERT_LT(s.image, images.size());
  ASSERT_GT(s.step, 0);
  const CollageImage& image = images[s.image];
  // The last pixel the renderer samples lies inside the image.
  const int64_t lastX = (static_cast<int64_t>(s.srcX) + static_cast<int64_t>(s.width - 1) * s.step) >> 16;
  const int64_t lastY = (static_cast<int64_t>(s.srcY) + static_cast<int64_t>(s.height - 1) * s.step) >> 16;
  EXPECT_GE(s.srcX, 0);
  EXPECT_GE(s.srcY, 0);
  EXPECT_LT(lastX, image.width) << "seed " << seed;
  EXPECT_LT(lastY, image.height) << "seed " << seed;
}

}  // namespace

TEST(CollagePlanner, CoversNinetyPercentWithinTheSnippetLimit) {
  CollagePlanner planner;
  for (uint32_t seed = 1; seed <= 1000; ++seed) {
    for (const auto& screen : kScreens) {
      planner.begin(screen.first, screen.second, kImages.data(), kImages.size(), seed);
      EXPECT_LE(planner.uncoveredCells() * 100, planner.cellCount() * (100 - CollageParams{}.coverPercent))
          << "seed " << seed;
      EXPECT_GT(planner.size(), 0);
      EXPECT_LE(planner.size(), CollagePlanner::MAX_SNIPPETS);
    }
  }
}

TEST(CollagePlanner, AveragesAboutFifteenSnippets) {
  CollagePlanner planner;
  int total = 0;
  constexpr int runs = 500;
  for (uint32_t seed = 1; seed <= runs; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    total += planner.size();
  }
  EXPECT_LE(total / runs, 20);
  EXPECT_GE(total / runs, 11);
}

TEST(CollagePlanner, UsesFourToNineImagesAndEachChosenOne) {
  CollagePlanner planner;
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    EXPECT_GE(planner.chosenCount(), CollageParams{}.minImages);
    EXPECT_LE(planner.chosenCount(), CollageParams{}.maxImages);
    std::set<uint16_t> used;
    for (int i = 0; i < planner.size(); ++i) used.insert(planner.at(i).image);
    EXPECT_EQ(used.size(), static_cast<size_t>(planner.chosenCount())) << "seed " << seed;
  }
}

TEST(CollagePlanner, KeepsPiecesOnScreenAndEveryCandidateInsideItsImage) {
  CollagePlanner planner;
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    for (int i = 0; i < planner.size(); ++i) {
      const CollageSnippet& s = planner.at(i);
      EXPECT_GT(s.width, 0);
      EXPECT_GT(s.height, 0);
      EXPECT_LT(s.x, 480);
      EXPECT_LT(s.y, 800);
      EXPECT_GT(s.x + s.width, 0);
      EXPECT_GT(s.y + s.height, 0);
      for (int c = 0; c < CollagePlanner::REGION_CANDIDATES; ++c) {
        CollageSnippet region{};
        planner.region(i, c, region);
        EXPECT_EQ(region.width, s.width);
        expectSourceInside(region, kImages, seed);
      }
    }
  }
}

TEST(CollagePlanner, LaysAboutHalfThePiecesBelowTheHeroes) {
  CollagePlanner planner;
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    const int others = planner.size() - planner.heroCount();
    const int below = planner.heroStart();
    // Half, rounded up, plus pieces that had to go below a protected core.
    EXPECT_GE(below, others / 2) << "seed " << seed;
    EXPECT_LE(below, others) << "seed " << seed;
  }
}

TEST(CollagePlanner, NeighbourBrightnessFollowsAcceptedSnippets) {
  CollagePlanner planner;
  planner.begin(480, 800, kImages.data(), kImages.size(), 7);
  EXPECT_EQ(planner.neighbourBrightness(1), -1);  // nothing accepted yet
  for (int i = 0; i < planner.size(); ++i) {
    CollageSnippet region{};
    planner.region(i, 0, region);
    planner.accept(i, region, 40);
  }
  for (int i = 0; i < planner.size(); ++i) {
    const int value = planner.neighbourBrightness(i);
    if (value >= 0) EXPECT_EQ(value, 40);
  }
}

TEST(CollagePlanner, RepeatsImagesWhenTheFolderHasTooFewOfThem) {
  const std::vector<CollageImage> one = {{480, 800}};
  CollagePlanner planner;
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    planner.begin(480, 800, one.data(), one.size(), seed);
    EXPECT_LE(planner.uncoveredCells() * 100, planner.cellCount() * (100 - CollageParams{}.coverPercent));
    for (int i = 0; i < planner.size(); ++i) EXPECT_EQ(planner.at(i).image, 0);
  }
}

TEST(CollagePlanner, EmptyListPlansNothing) {
  CollagePlanner planner;
  planner.begin(480, 800, nullptr, 0, 7);
  EXPECT_EQ(planner.size(), 0);
}

TEST(CollagePlanner, TornEdgeAndMarginsStayWithinTheirDepth) {
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    for (int edge = 0; edge < 4; ++edge) {
      for (int pos = 0; pos < 1000; ++pos) {
        const int cut = collageTear(seed, edge, pos);
        EXPECT_GE(cut, 0);
        EXPECT_LE(cut, COLLAGE_TEAR_MAX);
      }
      CollageSnippet s{};
      s.seed = seed * 2654435761u;
      s.border = 4;
      EXPECT_GE(collageMargin(s, edge), 4);
      EXPECT_LE(collageMargin(s, edge), 6);
    }
  }
}

TEST(CollagePlanner, RegionCandidatesCentreOnTheThirdsAndMiddleLines) {
  // Down, candidate 0 centres on the upper thirds line, 1 on the middle, 2 on the lower thirds line, give or
  // take 1/16 of the image, unless the window is too tall to get there; windows never leave the image.
  CollagePlanner planner;
  int hits[3] = {};
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    for (int i = 0; i < planner.size(); ++i) {
      for (int c = 0; c < CollagePlanner::REGION_CANDIDATES; ++c) {
        CollageSnippet r{};
        planner.region(i, c, r);
        expectSourceInside(r, kImages, seed);
        if (c > 2) continue;
        const int64_t imageH = static_cast<int64_t>(kImages[r.image].height) << 16;
        const int64_t spanY = static_cast<int64_t>(r.height) * r.step;
        const int64_t line = imageH * (c + 2) / 6;
        const int64_t centre = r.srcY + spanY / 2;
        const bool clamped = r.srcY == 0 || r.srcY + spanY >= imageH - 1;
        if (!clamped) {
          EXPECT_LE(std::abs(centre - line), imageH / 16 + 1) << "seed " << seed;
          ++hits[c];
        }
      }
    }
  }
  for (const int h : hits) EXPECT_GT(h, 100);
}

TEST(CollagePlanner, AtMostOneHeroShowsNearlyItsWholePicture) {
  CollagePlanner planner;
  int collagesWithWhole = 0;
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    int wholes = 0;
    for (int i = 0; i < planner.size(); ++i) {
      if (!planner.at(i).whole) continue;
      ++wholes;
      CollageSnippet r{};
      planner.region(i, 0, r);
      expectSourceInside(r, kImages, seed);
      const int64_t imageW = static_cast<int64_t>(kImages[r.image].width) << 16;
      const int64_t imageH = static_cast<int64_t>(kImages[r.image].height) << 16;
      const int64_t spanX = static_cast<int64_t>(r.width) * r.step;
      const int64_t spanY = static_cast<int64_t>(r.height) * r.step;
      // One axis spans at least 85 % of the picture (up to rounding of the step).
      EXPECT_TRUE(spanX * 100 >= (imageW - 2 * r.width) * 85 || spanY * 100 >= (imageH - 2 * r.height) * 85)
          << "seed " << seed;
    }
    EXPECT_LE(wholes, 1) << "seed " << seed;
    collagesWithWhole += wholes;
  }
  // About 70 % of the collages have one.
  EXPECT_GT(collagesWithWhole, 150);
  EXPECT_LT(collagesWithWhole, 270);
}

TEST(CollagePlanner, RepeatPermilleSeesTheSameImageRegionOnly) {
  CollagePlanner planner;
  planner.begin(480, 800, kImages.data(), kImages.size(), 7);
  ASSERT_GT(planner.size(), 1);
  CollageSnippet first{};
  planner.region(0, 0, first);
  EXPECT_EQ(planner.repeatPermille(0, first), 0);  // nothing accepted yet
  planner.accept(0, first, 128);
  // The same window again for another snippet of the same image repeats it fully.
  for (int i = 1; i < planner.size(); ++i) {
    CollageSnippet same = planner.at(i);
    same.srcX = first.srcX;
    same.srcY = first.srcY;
    same.step = first.step;
    same.width = first.width;
    same.height = first.height;
    if (same.image == first.image) {
      EXPECT_GE(planner.repeatPermille(i, same), 990);
    } else {
      EXPECT_EQ(planner.repeatPermille(i, same), 0);
    }
  }
}

TEST(CollagePlanner, PiecesOnTopKeepOffProtectedHeroCores) {
  // With all pieces on top, about 58 % of the hero cores were covered (host simulation); layered, under 1 %.
  CollagePlanner planner;
  int permille = 0;
  constexpr int runs = 500;
  for (uint32_t seed = 1; seed <= runs; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    EXPECT_GE(planner.heroCount(), 2);
    EXPECT_LE(planner.heroCount(), 3);
    permille += planner.coveredCorePermille();
  }
  EXPECT_LE(permille / runs, 50);
}

TEST(CollagePlanner, FollowsItsParametersAtTheirLimits) {
  CollageParams sparse;
  sparse.minImages = 1;
  sparse.maxImages = 1;
  sparse.heroes = 1;
  sparse.pieces = 4;
  sparse.coverPercent = 60;
  sparse.belowPercent = 0;
  sparse.protectPercent = 0;
  sparse.maxZoomPercent = 100;
  CollageParams dense;
  dense.minImages = 12;
  dense.maxImages = 12;
  dense.heroes = 4;
  dense.pieces = 24;
  dense.coverPercent = 95;
  dense.belowPercent = 100;
  dense.protectPercent = 100;
  dense.maxZoomPercent = 300;
  CollagePlanner planner;
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    for (const CollageParams& params : {sparse, dense}) {
      planner.begin(480, 800, kImages.data(), kImages.size(), seed, params);
      EXPECT_EQ(planner.chosenCount(), params.minImages) << "seed " << seed;
      EXPECT_EQ(planner.heroCount(), params.heroes) << "seed " << seed;
      EXPECT_LE(planner.uncoveredCells() * 100, planner.cellCount() * (100 - params.coverPercent)) << "seed " << seed;
      EXPECT_LE(planner.size(), CollagePlanner::MAX_SNIPPETS);
      const int others = planner.size() - planner.heroCount();
      if (params.belowPercent == 0) EXPECT_EQ(planner.heroStart(), 0) << "seed " << seed;
      if (params.belowPercent == 100) EXPECT_EQ(planner.heroStart(), others) << "seed " << seed;
      for (int i = 0; i < planner.size(); ++i) {
        CollageSnippet region{};
        planner.region(i, 0, region);
        expectSourceInside(region, kImages, seed);
      }
    }
  }
}

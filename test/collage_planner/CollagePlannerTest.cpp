#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <vector>

#include "CollagePlanner.h"

namespace {

struct Plan {
  std::vector<CollageSnippet> snippets;
  int chosen = 0;
  int uncovered = 0;
};

Plan run(const int width, const int height, const std::vector<CollageImage>& images, const uint32_t seed) {
  CollagePlanner planner;
  planner.begin(width, height, images.data(), images.size(), seed);
  Plan plan;
  CollageSnippet snippet{};
  while (planner.next(snippet)) plan.snippets.push_back(snippet);
  plan.chosen = planner.chosenCount();
  plan.uncovered = planner.uncoveredCells();
  return plan;
}

const std::vector<CollageImage> kImages = {{480, 800},  {1200, 1600}, {800, 480},  {300, 300},
                                           {2048, 900}, {640, 640},   {480, 2000}, {1024, 768},
                                           {64, 64},    {1600, 1200}, {500, 700},  {900, 1200}};

}  // namespace

TEST(CollagePlanner, CoversTheScreenWithinTheSnippetLimit) {
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    for (const auto& screen : {std::pair{480, 800}, std::pair{800, 480}, std::pair{528, 792}}) {
      const Plan plan = run(screen.first, screen.second, kImages, seed);
      EXPECT_EQ(plan.uncovered, 0) << "seed " << seed;
      EXPECT_LE(plan.snippets.size(), static_cast<size_t>(CollagePlanner::MAX_SNIPPETS));
    }
  }
}

TEST(CollagePlanner, UsesThreeToTenImagesAndEachChosenOne) {
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    const Plan plan = run(480, 800, kImages, seed);
    EXPECT_GE(plan.chosen, CollagePlanner::MIN_IMAGES);
    EXPECT_LE(plan.chosen, CollagePlanner::MAX_IMAGES);
    std::set<uint16_t> used;
    for (const auto& s : plan.snippets) used.insert(s.image);
    EXPECT_EQ(used.size(), static_cast<size_t>(plan.chosen)) << "seed " << seed;
  }
}

TEST(CollagePlanner, KeepsPiecesOnScreenAndSourcesInsideTheirImage) {
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    const Plan plan = run(480, 800, kImages, seed);
    for (const auto& s : plan.snippets) {
      ASSERT_LT(s.image, kImages.size());
      EXPECT_GT(s.width, 0);
      EXPECT_GT(s.height, 0);
      EXPECT_LT(s.x, 480);
      EXPECT_LT(s.y, 800);
      EXPECT_GT(s.x + s.width, 0);
      EXPECT_GT(s.y + s.height, 0);
      EXPECT_GT(s.step, 0);
      const CollageImage& image = kImages[s.image];
      // The last pixel the renderer samples lies inside the image.
      const int64_t lastX = (static_cast<int64_t>(s.srcX) + static_cast<int64_t>(s.width - 1) * s.step) >> 16;
      const int64_t lastY = (static_cast<int64_t>(s.srcY) + static_cast<int64_t>(s.height - 1) * s.step) >> 16;
      EXPECT_GE(s.srcX, 0);
      EXPECT_GE(s.srcY, 0);
      EXPECT_LT(lastX, image.width) << "seed " << seed;
      EXPECT_LT(lastY, image.height) << "seed " << seed;
    }
  }
}

TEST(CollagePlanner, RepeatsImagesWhenTheFolderHasFewerThanThree) {
  const std::vector<CollageImage> one = {{480, 800}};
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    const Plan plan = run(480, 800, one, seed);
    EXPECT_EQ(plan.uncovered, 0);
    for (const auto& s : plan.snippets) EXPECT_EQ(s.image, 0);
  }
}

TEST(CollagePlanner, EmptyListPlansNothing) {
  CollagePlanner planner;
  planner.begin(480, 800, nullptr, 0, 7);
  CollageSnippet snippet{};
  EXPECT_FALSE(planner.next(snippet));
}

TEST(CollagePlanner, TornEdgeStaysWithinItsDepth) {
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    for (int edge = 0; edge < 4; ++edge) {
      for (int pos = 0; pos < 1000; ++pos) {
        const int cut = collageTear(seed, edge, pos);
        EXPECT_GE(cut, 0);
        EXPECT_LE(cut, COLLAGE_TEAR_MAX);
      }
    }
  }
}

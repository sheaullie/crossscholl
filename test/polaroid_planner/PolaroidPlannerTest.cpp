#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

#include "PolaroidPlanner.h"

namespace {

const std::vector<CollageImage> kImages = {{480, 800},  {1200, 1600}, {800, 480},  {300, 300},
                                           {2048, 900}, {640, 640},   {480, 2000}, {1024, 768},
                                           {64, 64},    {1600, 1200}, {500, 700},  {900, 1200}};
const std::pair<int, int> kScreens[] = {{480, 800}, {800, 480}, {528, 792}};

void expectWindowInside(const Polaroid& p, const std::vector<CollageImage>& images, const uint32_t seed) {
  ASSERT_LT(p.image, images.size());
  ASSERT_GT(p.step, 0);
  const CollageImage& image = images[p.image];
  // The last pixel the renderer samples lies inside the image.
  const int64_t lastX = (static_cast<int64_t>(p.srcX) + static_cast<int64_t>(p.photo - 1) * p.step) >> 16;
  const int64_t lastY = (static_cast<int64_t>(p.srcY) + static_cast<int64_t>(p.photo - 1) * p.step) >> 16;
  EXPECT_GE(p.srcX, 0);
  EXPECT_GE(p.srcY, 0);
  EXPECT_LT(lastX, image.width) << "seed " << seed;
  EXPECT_LT(lastY, image.height) << "seed " << seed;
}

}  // namespace

TEST(PolaroidPlanner, CountAndDistinctPicturesFollowTheSettings) {
  PolaroidPlanner planner;
  PolaroidParams params;
  params.minCount = 3;
  params.maxCount = 6;
  std::set<int> counts;
  for (uint32_t seed = 1; seed <= 500; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed, params);
    EXPECT_GE(planner.size(), 3);
    EXPECT_LE(planner.size(), 6);
    counts.insert(planner.size());
    std::set<uint16_t> pictures;
    for (int i = 0; i < planner.size(); ++i) pictures.insert(planner.at(i).image);
    EXPECT_EQ(static_cast<int>(pictures.size()), planner.size()) << "seed " << seed;
  }
  EXPECT_EQ(counts.size(), 4u);  // every count from 3 to 6 occurs
}

TEST(PolaroidPlanner, FramesHaveInstantPrintProportionsAndAPhotoThatFitsTheBuffer) {
  PolaroidPlanner planner;
  PolaroidParams params;
  params.minCount = 2;
  params.maxCount = 12;
  for (uint32_t seed = 1; seed <= 500; ++seed) {
    for (const auto& screen : kScreens) {
      planner.begin(screen.first, screen.second, kImages.data(), kImages.size(), seed, params);
      for (int i = 0; i < planner.size(); ++i) {
        const Polaroid& p = planner.at(i);
        EXPECT_LE(p.photo, PolaroidPlanner::MAX_PHOTO);
        EXPECT_EQ(p.photo + 2 * p.border, p.width) << "seed " << seed;
        EXPECT_GT(p.height - p.border - p.photo, 3 * p.border) << "the bottom border is the wide one";
        expectWindowInside(p, kImages, seed);
        EXPECT_EQ(p.width, planner.at(0).width) << "all prints of a wall have the same size";
        EXPECT_EQ(p.height, planner.at(0).height);
      }
    }
  }
}

TEST(PolaroidPlanner, TiltStaysWithinTheMaximumAndZeroMeansStraight) {
  PolaroidPlanner planner;
  for (const int maxTilt : {0, 8, 15}) {
    PolaroidParams params;
    params.maxTiltDegrees = static_cast<uint8_t>(maxTilt);
    for (uint32_t seed = 1; seed <= 300; ++seed) {
      planner.begin(480, 800, kImages.data(), kImages.size(), seed, params);
      for (int i = 0; i < planner.size(); ++i) {
        const Polaroid& p = planner.at(i);
        const double angle = std::atan2(p.sin16, p.cos16) * 180.0 / 3.14159265358979;
        EXPECT_LE(std::fabs(angle), maxTilt + 0.01) << "seed " << seed;
        if (maxTilt == 0) EXPECT_EQ(p.sin16, 0);
      }
    }
  }
}

TEST(PolaroidPlanner, MostOfEachPrintStaysOnScreenButSomeReachPastTheEdges) {
  PolaroidPlanner planner;
  PolaroidParams params;
  params.minCount = 2;
  params.maxCount = 12;
  params.maxTiltDegrees = 15;
  int cut = 0;
  int total = 0;
  for (uint32_t seed = 1; seed <= 500; ++seed) {
    for (const auto& screen : kScreens) {
      planner.begin(screen.first, screen.second, kImages.data(), kImages.size(), seed, params);
      for (int i = 0; i < planner.size(); ++i) {
        const Polaroid& p = planner.at(i);
        const int left = std::max(0, p.cx - p.halfW);
        const int right = std::min(screen.first, p.cx + p.halfW);
        const int top = std::max(0, p.cy - p.halfH);
        const int bottom = std::min(screen.second, p.cy + p.halfH);
        const double visible = static_cast<double>(right - left) * (bottom - top);
        const double whole = 4.0 * p.halfW * p.halfH;
        EXPECT_GE(visible, 0.65 * whole) << "seed " << seed << " print " << i;
        cut += visible < 0.95 * whole;
        ++total;
      }
    }
  }
  EXPECT_GT(cut * 100, total * 30);
  EXPECT_LT(cut * 100, total * 90);
}

TEST(PolaroidPlanner, NoPrintIsBuriedUnderAnother) {
  PolaroidPlanner planner;
  PolaroidParams params;
  params.minCount = 2;
  params.maxCount = 12;
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    for (const auto& screen : kScreens) {
      planner.begin(screen.first, screen.second, kImages.data(), kImages.size(), seed, params);
      for (int i = 0; i < planner.size(); ++i) {
        for (int j = i + 1; j < planner.size(); ++j) {
          const double distance = std::hypot(planner.at(i).cx - planner.at(j).cx, planner.at(i).cy - planner.at(j).cy);
          EXPECT_GE(distance, 0.5 * planner.at(i).width) << "seed " << seed;
        }
      }
    }
  }
}

TEST(PolaroidPlanner, PrintsCoverTheScreenWithoutLargeGaps) {
  PolaroidPlanner planner;
  PolaroidParams params;
  params.minCount = 2;
  params.maxCount = 12;
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    for (const auto& screen : kScreens) {
      planner.begin(screen.first, screen.second, kImages.data(), kImages.size(), seed, params);
      // Share of 8 px cells inside at least one print's bounding box.
      int covered = 0;
      int cells = 0;
      for (int y = 4; y < screen.second; y += 8) {
        for (int x = 4; x < screen.first; x += 8, ++cells) {
          for (int i = 0; i < planner.size(); ++i) {
            const Polaroid& p = planner.at(i);
            if (std::abs(x - p.cx) <= p.halfW && std::abs(y - p.cy) <= p.halfH) {
              ++covered;
              break;
            }
          }
        }
      }
      EXPECT_GE(covered * 100, cells * 35) << "seed " << seed << " prints " << planner.size();
    }
  }
}

TEST(PolaroidPlanner, RegionsAreSquareInsideThePictureAndVaryFromWallToWall) {
  PolaroidPlanner planner;
  std::vector<std::set<std::pair<int32_t, int32_t>>> origins(kImages.size());
  std::vector<std::set<int32_t>> steps(kImages.size());
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed);
    for (int i = 0; i < planner.size(); ++i) {
      for (int c = 0; c < PolaroidPlanner::REGION_CANDIDATES; ++c) {
        CollageSnippet r{};
        planner.region(i, c, r);
        EXPECT_EQ(r.width, planner.at(i).photo);
        EXPECT_EQ(r.height, planner.at(i).photo);
        Polaroid window = planner.at(i);
        window.srcX = r.srcX;
        window.srcY = r.srcY;
        window.step = r.step;
        expectWindowInside(window, kImages, seed);
        origins[r.image].insert({r.srcX, r.srcY});
        steps[r.image].insert(r.step);
      }
    }
  }
  for (size_t image = 0; image < kImages.size(); ++image) {
    if (kImages[image].width == kImages[image].height || kImages[image].width < 300) continue;
    EXPECT_GE(origins[image].size(), 20u) << "image " << image;
    EXPECT_GE(steps[image].size(), 5u) << "image " << image << " is shown at several zooms";
  }
}

TEST(PolaroidPlanner, FastenersFollowTheSetting) {
  PolaroidPlanner planner;
  PolaroidParams params;
  params.fasteners = false;
  for (uint32_t seed = 1; seed <= 100; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed, params);
    for (int i = 0; i < planner.size(); ++i) EXPECT_EQ(planner.at(i).fastener, PolaroidFastener::None);
  }
  params.fasteners = true;
  int fixed = 0;
  int total = 0;
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    planner.begin(480, 800, kImages.data(), kImages.size(), seed, params);
    for (int i = 0; i < planner.size(); ++i, ++total) fixed += planner.at(i).fastener != PolaroidFastener::None;
  }
  EXPECT_GT(fixed * 100, total * 60);  // most prints are fixed
}

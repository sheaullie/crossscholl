#include "SlideshowSettings.h"

#include <FsHelpers.h>
#include <HalStorage.h>
#include <Memory.h>
#include <esp_random.h>

#include <algorithm>
#include <iterator>
#include <vector>

void SlideshowSettings::sanitize() {
  mode = std::min<uint8_t>(mode, MODE_COUNT - 1);
  interval = std::min<uint8_t>(interval, INTERVAL_COUNT - 1);
  orientation = std::min<uint8_t>(orientation, ORIENTATION_COUNT - 1);
  startMode = std::min<uint8_t>(startMode, START_MODE_COUNT - 1);
  style = std::min<uint8_t>(style, STYLE_COUNT - 1);
  minImages = std::clamp<uint8_t>(minImages, 1, 12);
  maxImages = std::clamp<uint8_t>(maxImages, minImages, 12);
  heroes = std::min<uint8_t>(heroes, HERO_CHOICES - 1);
  pieces = std::clamp<uint8_t>(pieces, 4, 24);
  coverPercent = std::clamp<uint8_t>(coverPercent, 60, 100);
  belowPercent = std::min<uint8_t>(belowPercent, 100);
  if (std::find(std::begin(PROTECT_PERCENT), std::end(PROTECT_PERCENT), protectPercent) == std::end(PROTECT_PERCENT)) {
    protectPercent = 75;
  }
  if (std::find(std::begin(ZOOM_PERCENT), std::end(ZOOM_PERCENT), maxZoomPercent) == std::end(ZOOM_PERCENT)) {
    maxZoomPercent = 200;
  }
}

std::string SlideshowSettings::startImage(const bool resumed) const {
  if (folder.empty()) return {};
  if ((resumed || startMode == RESUME) && !lastImage.empty() && FsHelpers::extractFolderPath(lastImage) == folder &&
      FsHelpers::hasImageExtension(lastImage) && Storage.exists(lastImage.c_str())) {
    return lastImage;
  }
  HalFile dir = Storage.open(folder.c_str());
  if (!dir || !dir.isDirectory()) return {};
  const auto name = makeUniqueNoThrow<char[]>(256);
  if (!name) return {};
  std::vector<std::string> images;
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (file.isDirectory()) continue;
    file.getName(name.get(), 256);
    if (name[0] != '.' && FsHelpers::hasImageExtension(std::string_view{name.get()})) images.emplace_back(name.get());
  }
  if (images.empty()) return {};
  FsHelpers::sortFileList(images);
  const size_t pick = startMode == RANDOM && !resumed ? esp_random() % images.size() : 0;
  return folder + (folder.back() == '/' ? "" : "/") + images[pick];
}

void SlideshowSettings::toJson(JsonDocument& doc) const {
  doc["folder"] = folder;
  doc["lastImage"] = lastImage;
  doc["mode"] = mode;
  doc["interval"] = interval;
  doc["orientation"] = orientation;
  doc["startMode"] = startMode;
  doc["style"] = style;
  doc["blankPage"] = blankPage;
  doc["minImages"] = minImages;
  doc["maxImages"] = maxImages;
  doc["heroes"] = heroes;
  doc["pieces"] = pieces;
  doc["coverPercent"] = coverPercent;
  doc["belowPercent"] = belowPercent;
  doc["protectPercent"] = protectPercent;
  doc["shadow"] = shadow;
  doc["maxZoomPercent"] = maxZoomPercent;
  doc["resumeOnBoot"] = resumeOnBoot;
}

bool SlideshowSettings::fromJson(JsonVariantConst doc) {
  folder = doc["folder"] | "";
  lastImage = doc["lastImage"] | "";
  mode = doc["mode"] | static_cast<uint8_t>(PLAIN);
  interval = doc["interval"] | static_cast<uint8_t>(2);
  orientation = doc["orientation"] | static_cast<uint8_t>(PORTRAIT);
  startMode = doc["startMode"] | static_cast<uint8_t>(RESUME);
  style = doc["style"] | static_cast<uint8_t>(AUTO);
  blankPage = doc["blankPage"] | false;
  minImages = doc["minImages"] | static_cast<uint8_t>(4);
  maxImages = doc["maxImages"] | static_cast<uint8_t>(9);
  heroes = doc["heroes"] | static_cast<uint8_t>(0);
  pieces = doc["pieces"] | static_cast<uint8_t>(12);
  coverPercent = doc["coverPercent"] | static_cast<uint8_t>(90);
  belowPercent = doc["belowPercent"] | static_cast<uint8_t>(50);
  protectPercent = doc["protectPercent"] | static_cast<uint8_t>(75);
  shadow = doc["shadow"] | true;
  maxZoomPercent = doc["maxZoomPercent"] | static_cast<uint16_t>(200);
  resumeOnBoot = doc["resumeOnBoot"] | false;
  sanitize();
  return true;
}

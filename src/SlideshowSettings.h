#pragma once
#include <ArduinoJson.h>
#include <GfxRenderer.h>
#include <PersistableStore.h>

#include <cstdint>
#include <string>

// Picture show (slideshow and art-mode collages): the options of the Picture show menu and where it left off.
class SlideshowSettings : public PersistableStore<SlideshowSettings> {
  SlideshowSettings() = default;

  friend class PersistableStore<SlideshowSettings>;

 public:
  enum Mode : uint8_t { PLAIN = 0, ART = 1, MODE_COUNT };
  enum Style : uint8_t { DITHER = 0, CONTRAST = 1, AUTO = 2, STYLE_COUNT };
  // The kind of art in art mode; each keeps its own options.
  enum ArtType : uint8_t { COLLAGE = 0, POLAROID = 1, ART_TYPE_COUNT };
  // What a new piece of art is laid on: the last one, or a white or black page.
  enum Background : uint8_t { LAYER = 0, WHITE = 1, BLACK = 2, BACKGROUND_COUNT };
  // Where a slideshow starts; waking a show that was switched off always continues at its picture.
  enum StartMode : uint8_t { FROM_START = 0, RESUME = 1, RANDOM = 2, START_MODE_COUNT };
  // How the frame stands; the show is drawn upright for it (the menus stay portrait).
  enum Orientation : uint8_t { PORTRAIT = 0, LANDSCAPE_CW = 1, LANDSCAPE_CCW = 2, ORIENTATION_COUNT };

  static constexpr int INTERVAL_COUNT = 9;
  static constexpr uint32_t INTERVAL_SECONDS[INTERVAL_COUNT] = {10, 30, 60, 300, 1800, 3600, 21600, 43200, 86400};
  static constexpr const char* INTERVAL_LABELS[INTERVAL_COUNT] = {"10 s", "30 s", "1 min", "5 min", "30 min",
                                                                  "1 h",  "6 h",  "12 h",  "24 h"};
  // From this interval on (5 min) the show saves power between changes.
  static constexpr uint8_t POWER_SAVE_FROM_INTERVAL = 3;

  // Choices for the art-mode menu rows.
  static constexpr int HERO_CHOICES = 5;  // 0: two or three at random, else that many
  static constexpr int PROTECT_CHOICES = 4;
  static constexpr uint8_t PROTECT_PERCENT[PROTECT_CHOICES] = {0, 50, 75, 100};
  static constexpr int ZOOM_CHOICES = 4;
  static constexpr uint16_t ZOOM_PERCENT[ZOOM_CHOICES] = {100, 150, 200, 300};

  std::string folder;
  std::string lastImage;  // last picture shown, to continue from
  uint8_t mode = PLAIN;
  uint8_t interval = 2;  // index into INTERVAL_SECONDS
  uint8_t orientation = PORTRAIT;
  uint8_t startMode = RESUME;
  // Art mode
  uint8_t artType = COLLAGE;
  // Collage
  uint8_t style = AUTO;
  uint8_t background = LAYER;
  uint8_t minImages = 4;
  uint8_t maxImages = 9;
  uint8_t heroes = 0;
  uint8_t pieces = 12;
  uint8_t coverPercent = 90;
  uint8_t belowPercent = 50;
  uint8_t protectPercent = 75;
  bool shadow = true;
  uint16_t maxZoomPercent = 200;
  // Polaroid wall
  uint8_t polaroidStyle = AUTO;
  uint8_t polaroidBackground = LAYER;
  uint8_t polaroidMin = 4;
  uint8_t polaroidMax = 7;
  uint8_t polaroidTilt = 8;  // degrees
  bool polaroidShadow = true;
  bool polaroidFasteners = true;
  // The show was running when the device was switched off: start straight into it.
  bool resumeOnBoot = false;

  uint32_t intervalMs() const { return INTERVAL_SECONDS[interval < INTERVAL_COUNT ? interval : 0] * 1000u; }
  bool savesPower() const { return interval >= POWER_SAVE_FROM_INTERVAL; }
  // The style and the background of the chosen art type.
  uint8_t& artStyle() { return artType == POLAROID ? polaroidStyle : style; }
  uint8_t artStyle() const { return artType == POLAROID ? polaroidStyle : style; }
  uint8_t& artBackground() { return artType == POLAROID ? polaroidBackground : background; }
  uint8_t artBackground() const { return artType == POLAROID ? polaroidBackground : background; }
  // The renderer orientation a running show draws in.
  GfxRenderer::Orientation rendererOrientation() const {
    return orientation == LANDSCAPE_CW    ? GfxRenderer::LandscapeClockwise
           : orientation == LANDSCAPE_CCW ? GfxRenderer::LandscapeCounterClockwise
                                          : GfxRenderer::Portrait;
  }
  // Landscape for a landscape-shaped picture shown outside the show (the sleep screen): the show's landscape
  // direction, or the clockwise one when the show runs in portrait.
  GfxRenderer::Orientation landscapeOrientation() const {
    return orientation == LANDSCAPE_CCW ? GfxRenderer::LandscapeCounterClockwise : GfxRenderer::LandscapeClockwise;
  }
  // Keeps every value in its menu range (also after hand-edited or older files).
  void sanitize();
  // The chosen folder exists and holds at least one picture.
  bool hasFolder() const { return !startImage().empty(); }
  // Where a show starts (startMode): the folder's first picture, the last picture shown when it is still in the
  // folder, or a random one; `resumed` (waking a show) always takes the last picture shown. Empty when the
  // folder holds no picture.
  std::string startImage(bool resumed = false) const;

  static const char* getFilePath() { return "/.crosspoint/slideshow.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);
};

#define SLIDESHOW SlideshowSettings::getInstance()

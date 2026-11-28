#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "CollagePlanner.h"
#include "MappedInputManager.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"

class Bitmap;

class BmpViewerActivity final : public Activity {
 public:
  // resumeSlideshow: restart the slideshow or art mode saved in APP_STATE (Home > Picture show).
  BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string filePath,
                    bool resumeSlideshow = false);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return slideshowIntervalMs != 0 || collageState == CollageState::Building; }
  // Lets a Bluetooth page turner step through the folder like the side buttons.
  bool acceptsRemoteInput() const override { return imageShown; }
  // Art mode: the screenshot buttons save the collage to /collages/ under a name never used before.
  ScreenshotInfo getScreenshotInfo() const override;
  void onScreenshotSaved(const char* path) override;

 private:
  enum class CollageState : uint8_t { Off, Building, Shown };

  void loadSiblingImages();
  bool openSibling(int delta, bool wrap);
  void showImage();
  void drawImage();
  void openMenu();
  void showMenu(int selected);
  void closeMenu();
  void confirmSleepCover();
  void doSetSleepCover();
  bool canSetSleepCover() const;
  bool hasMenu() const;
  const char* menuLabel() const;
  // A running slideshow keeps the loading popup and the button hints off the picture.
  bool showImageHints() const { return slideshowIntervalMs == 0; }
  bool renderImage();
  bool saveJpegSleepCover();

  // Art mode: collages of torn snippets from the folder's BMP files.
  bool folderHasBmp() const;
  void rememberSlideshow() const;
  bool enableArtMode();
  void disableArtMode();
  void startCollage(bool blank);
  void stepCollage();
  bool drawSnippet(int index);
  uint8_t sampleRegion(const Bitmap& bitmap, const CollageSnippet& region, uint16_t* histogram, int& spread) const;
  void handleCollageInput();

  std::string filePath;
  bool resumeSlideshow = false;
  std::vector<std::string> siblingImages;
  int currentImageIndex = -1;
  OptionPopup menuPopup;
  // Slideshow: 0 is off. Kept only while this screen is open.
  uint32_t slideshowIntervalMs = 0;
  unsigned long lastImageShownMs = 0;
  bool imageShown = false;

  // Art mode, kept only while this screen is open.
  bool artMode = false;
  enum class ArtStyle : uint8_t { Dither, Contrast, Auto };
  // Contrast: hard black/white at a threshold fitted to each snippet. Auto: contrast where a snippet splits
  // clearly into dark and light, dither elsewhere.
  ArtStyle artStyle = ArtStyle::Auto;
  bool artBlankPage = false;  // start each collage on white instead of over the last one
  CollageState collageState = CollageState::Off;
  bool collageBlank = false;
  bool firstSnippet = false;
  int collageIndex = 0;  // next planned snippet to draw
  bool menuOverCollage = false;
  bool collagePageStored = false;
  CollagePlanner planner;
  std::vector<std::string> artNames;
  std::vector<CollageImage> artSizes;
  // One BMP row and its gray values, sized for the widest art image.
  std::unique_ptr<uint8_t[]> artRowBuffer;
  std::unique_ptr<uint8_t[]> artGray;
  // Gray-level histograms of the candidate being measured and of the best one so far (2 x 256 counts).
  std::unique_ptr<uint16_t[]> artHistograms;
};

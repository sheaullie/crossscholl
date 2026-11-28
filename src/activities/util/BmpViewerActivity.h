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

class BmpViewerActivity final : public Activity {
 public:
  BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string filePath);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return slideshowIntervalMs != 0 || collageState == CollageState::Building; }
  // Lets a Bluetooth page turner step through the folder like the side buttons.
  bool acceptsRemoteInput() const override { return imageShown; }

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
  bool enableArtMode();
  void disableArtMode();
  void startCollage(bool blank);
  void stepCollage();
  bool drawSnippet(const CollageSnippet& snippet);
  void handleCollageInput();

  std::string filePath;
  std::vector<std::string> siblingImages;
  int currentImageIndex = -1;
  OptionPopup menuPopup;
  // Slideshow: 0 is off. Kept only while this screen is open.
  uint32_t slideshowIntervalMs = 0;
  unsigned long lastImageShownMs = 0;
  bool imageShown = false;

  // Art mode, kept only while this screen is open.
  bool artMode = false;
  bool artContrast = false;   // hard black/white instead of a dither pattern
  bool artBlankPage = false;  // start each collage on white instead of over the last one
  CollageState collageState = CollageState::Off;
  bool collageBlank = false;
  bool firstSnippet = false;
  bool menuOverCollage = false;
  bool collagePageStored = false;
  CollagePlanner planner;
  std::vector<std::string> artNames;
  std::vector<CollageImage> artSizes;
  // One BMP row and its gray values, sized for the widest art image.
  std::unique_ptr<uint8_t[]> artRowBuffer;
  std::unique_ptr<uint8_t[]> artGray;
};

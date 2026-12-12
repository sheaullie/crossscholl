#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "CollagePlanner.h"
#include "MappedInputManager.h"
#include "PolaroidPlanner.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"

class Bitmap;

class BmpViewerActivity final : public Activity {
 public:
  // Single: one picture opened from the file browser. Show: the Picture show with the options in SLIDESHOW.
  // Resumed: the Picture show after switching on again, with its last frame already back in the framebuffer.
  enum class Launch : uint8_t { Single, Show, Resumed };
  BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string filePath,
                    Launch launch = Launch::Single);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return slideshowIntervalMs != 0 || collageState == CollageState::Building; }
  // Lets a Bluetooth page turner step through the folder like the side buttons.
  // Off while saving power: the radio stays off until a button wakes the show.
  bool acceptsRemoteInput() const override { return imageShown && !powerSaving; }
  // A running slideshow or art mode: Back leads to the Picture show menu, switching off keeps the picture.
  bool isPictureShow() const override { return slideshowIntervalMs != 0 || artMode; }
  // Art mode: the screenshot buttons save the collage to /collages/ under a name never used before.
  ScreenshotInfo getScreenshotInfo() const override;
  void onScreenshotSaved(const char* path) override;
  void prepareForSleep() override { sleepPending = true; }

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
  CollageParams collageParams() const;
  void leave();

  // Power saving for long intervals: Bluetooth off and light sleep until the next change or a button press.
  bool mayNap() const;
  void nap();
  void wakeUp();
  bool enableArtMode();
  void disableArtMode();
  void startCollage(bool blank);
  void stepCollage();
  bool drawSnippet(int index);
  // Polaroid wall (docs/specs/004-polaroid-wall.md): one tilted print with its shadow and fastener.
  bool drawPolaroid(int index);
  uint8_t sampleRegion(const Bitmap& bitmap, const CollageSnippet& region, uint16_t* histogram, int& spread,
                       int& detail) const;
  void handleCollageInput();

  std::string filePath;
  Launch launch = Launch::Single;
  std::vector<std::string> siblingImages;
  int currentImageIndex = -1;
  // Start = Random: the folder's pictures in shuffled order (indices into siblingImages, 2 bytes each) and the
  // position in it; empty otherwise.
  std::vector<uint16_t> shuffleOrder;
  size_t shufflePos = 0;
  // Shuffles all pictures, `first` (when >= 0) at the front.
  void shuffleFrom(int first);
  OptionPopup menuPopup;
  // Slideshow: 0 is off. Kept only while this screen is open.
  uint32_t slideshowIntervalMs = 0;
  unsigned long lastImageShownMs = 0;
  bool imageShown = false;
  bool sleepPending = false;         // leaving for sleep: a Picture show keeps its picture on screen
  bool rotated = false;              // a Picture show drawing in the show's orientation (SLIDESHOW.orientation)
  bool paintSleepMoon = false;       // drawImage(): add the sleep moon to every pass
  bool grayImageDrawn = false;       // drawImage() drew a grayscale BMP (with the moon when asked)
  bool powerSaving = false;          // Bluetooth off; the show changes on its own until a button wakes it
  bool swallowUntilRelease = false;  // the button press that woke the show does nothing else
  unsigned long lastInputMs = 0;

  // Art mode; its style and look come from SLIDESHOW. Contrast: hard black/white at a threshold fitted to each
  // snippet. Auto: contrast where a snippet splits clearly into dark and light, dither elsewhere.
  bool artMode = false;
  CollageState collageState = CollageState::Off;
  bool collageBlank = false;
  bool firstSnippet = false;
  int collageIndex = 0;  // next planned snippet to draw
  bool menuOverCollage = false;
  bool collagePageStored = false;
  CollagePlanner planner;
  PolaroidPlanner polaroids;
  bool polaroidWall = false;    // the art being built is a Polaroid wall (fixed when it starts)
  bool artTypeChanged = false;  // the in-show menu switched the art: closing it starts the other one
  std::vector<std::string> artNames;
  std::vector<CollageImage> artSizes;
  // One BMP row and its gray values, sized for the widest art image.
  std::unique_ptr<uint8_t[]> artRowBuffer;
  std::unique_ptr<uint8_t[]> artGray;
  // Gray-level histograms of the candidate being measured and of the best one so far (2 x 256 counts).
  std::unique_ptr<uint16_t[]> artHistograms;
};

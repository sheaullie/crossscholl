#include "BmpViewerActivity.h"

#include <Bitmap.h>
#include <BlePageTurner.h>
#include <Epub/converters/DirectPixelWriter.h>
#include <Epub/converters/DitherUtils.h>
#include <Epub/converters/JpegToFramebufferConverter.h>
#include <Epub/converters/PngToFramebufferConverter.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <esp_random.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <iterator>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "SlideshowSettings.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/SleepMoon.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookCacheUtils.h"

namespace {
constexpr char CUSTOM_SLEEP_ROOT_BMP[] = "/sleep.bmp";
constexpr char CUSTOM_SLEEP_TMP_BMP[] = "/sleep.bmp.tmp";
constexpr char JPEG_SLEEP_TMP_PXC[] = "/sleep.bmp.pxc.tmp";
constexpr char TRANSPARENT_SLEEP_ROOT_BMP[] = "/sleep-overlay.bmp";
constexpr char TRANSPARENT_SLEEP_ROOT_PNG[] = "/sleep-overlay.png";
constexpr size_t COPY_BUFFER_SIZE = 2048;
constexpr uint8_t GRAYSCALE_PALETTE[] = {0, 0, 0, 0, 85, 85, 85, 0, 170, 170, 170, 0, 255, 255, 255, 0};

// Menu rows for the interval: Off, then SlideshowSettings::INTERVAL_SECONDS.
constexpr int SLIDESHOW_INTERVAL_COUNT = SlideshowSettings::INTERVAL_COUNT + 1;

// Art mode bounds: the row buffers stay at most 8 KiB + 2 KiB, the name list at a few KiB.
constexpr int ART_MAX_WIDTH = 2048;
constexpr size_t ART_MAX_IMAGES = 256;

enum class MenuItem : uint8_t { Interval, ArtMode, ArtType, ArtStyle, ArtBackground, SleepCover };
struct MenuEntry {
  MenuItem item;
  uint8_t value;
};

std::string labelled(const char* name, const char* value) { return std::string(name) + ": " + value; }

RenderConfig fitImage(const ImageDimensions& dimensions, const GfxRenderer& renderer) {
  const float scale = std::min({static_cast<float>(renderer.getScreenWidth()) / dimensions.width,
                                static_cast<float>(renderer.getScreenHeight()) / dimensions.height, 1.0f});
  const int width = std::max(1, std::min(renderer.getScreenWidth(), static_cast<int>(dimensions.width * scale)));
  const int height = std::max(1, std::min(renderer.getScreenHeight(), static_cast<int>(dimensions.height * scale)));
  RenderConfig config{(renderer.getScreenWidth() - width) / 2, (renderer.getScreenHeight() - height) / 2, width,
                      height};
  config.useExactDimensions = true;
  return config;
}

bool overlaySleepMode() {
  const uint8_t mode = SETTINGS.sleepScreen;
  return mode == CrossPointSettings::SLEEP_SCREEN_MODE::TRANSPARENT_CUSTOM ||
         mode == CrossPointSettings::SLEEP_SCREEN_MODE::COVER_TRANSPARENT;
}
}  // namespace

BmpViewerActivity::BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string path,
                                     const Launch how)
    : Activity("BmpViewer", renderer, mappedInput), filePath(std::move(path)), launch(how) {}

void BmpViewerActivity::loadSiblingImages() {
  siblingImages.clear();
  currentImageIndex = -1;

  if (filePath.empty()) return;

  std::string dirPath = FsHelpers::extractFolderPath(filePath);
  size_t lastSlash = filePath.find_last_of('/');
  std::string fileName = (lastSlash != std::string::npos) ? filePath.substr(lastSlash + 1) : filePath;

  auto dir = Storage.open(dirPath.c_str());
  if (!dir || !dir.isDirectory()) {
    if (dir) dir.close();
    return;
  }

  const auto name = makeUniqueNoThrow<char[]>(500);
  if (!name) {
    LOG_ERR("BMP", "OOM: sibling filename buffer");
    return;
  }
  size_t imageCount = 0;
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (file.isDirectory()) continue;
    file.getName(name.get(), 500);
    if (name[0] != '.' && FsHelpers::hasImageExtension(std::string_view{name.get()})) ++imageCount;
  }
  dir.rewindDirectory();
  siblingImages.reserve(imageCount);

  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (!file.isDirectory()) {
      file.getName(name.get(), 500);
      if (name[0] != '.') {
        std::string fname(name.get());
        if (FsHelpers::hasImageExtension(fname)) {
          siblingImages.push_back(fname);
        }
      }
    }
    file.close();
  }
  dir.close();

  FsHelpers::sortFileList(siblingImages);

  const auto image = std::find(siblingImages.begin(), siblingImages.end(), fileName);
  if (image != siblingImages.end()) {
    currentImageIndex = static_cast<int>(image - siblingImages.begin());
  }
}

bool BmpViewerActivity::canSetSleepCover() const {
  return FsHelpers::hasBmpExtension(filePath) || FsHelpers::hasJpgExtension(filePath) ||
         (overlaySleepMode() && FsHelpers::hasPngExtension(filePath));
}

bool BmpViewerActivity::hasMenu() const { return siblingImages.size() > 1 || canSetSleepCover() || folderHasBmp(); }

const char* BmpViewerActivity::menuLabel() const { return hasMenu() ? tr(STR_SLIDESHOW) : ""; }

bool BmpViewerActivity::renderImage() {
  const bool jpeg = FsHelpers::hasJpgExtension(filePath);
  JpegToFramebufferConverter jpegDecoder;
  PngToFramebufferConverter pngDecoder;
  ImageToFramebufferDecoder& decoder =
      jpeg ? static_cast<ImageToFramebufferDecoder&>(jpegDecoder) : static_cast<ImageToFramebufferDecoder&>(pngDecoder);
  ImageDimensions dimensions;
  if (!decoder.getDimensions(filePath, dimensions)) return false;
  if (dimensions.width <= 0 || dimensions.height <= 0) return false;

  const auto config = fitImage(dimensions, renderer);
  const bool hasPrevious = siblingImages.size() > 1 && currentImageIndex > 0;
  const bool hasNext = siblingImages.size() > 1 && currentImageIndex != -1 &&
                       currentImageIndex < static_cast<int>(siblingImages.size()) - 1;
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), menuLabel(), hasPrevious ? "<" : "", hasNext ? ">" : "");
  const auto drawDecoded = [&]() {
    if (!decoder.decodeToFramebuffer(filePath, renderer, config)) return false;
    if (showImageHints()) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    return true;
  };

  if (!drawDecoded()) return false;
  if (!jpeg) {
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return true;
  }

  const bool absolute = renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported();
  if (absolute && !renderer.displayGrayscaleBase(HalDisplay::GrayscaleMode::Absolute)) return false;
  if (!absolute) renderer.displayGrayscaleBase(HalDisplay::HALF_REFRESH);
  bool ready = true;
  // ponytail: decode each plane; add a pixel cache if large-image latency needs it.
  for (const auto mode : {GfxRenderer::GRAYSCALE_LSB, GfxRenderer::GRAYSCALE_MSB}) {
    renderer.clearScreen(absolute ? 0xFF : 0x00);
    renderer.setRenderMode(mode);
    if (!drawDecoded()) {
      ready = false;
      break;
    }
    if (mode == GfxRenderer::GRAYSCALE_LSB) {
      renderer.copyGrayscaleLsbBuffers();
    } else {
      renderer.copyGrayscaleMsbBuffers();
    }
  }
  if (ready) renderer.displayGrayBuffer();

  renderer.setRenderMode(GfxRenderer::BW);
  renderer.clearScreen();
  if (!drawDecoded()) ready = false;
  renderer.cleanupGrayscaleWithFrameBuffer();
  return ready;
}

void BmpViewerActivity::onEnter() {
  Activity::onEnter();
  lastInputMs = millis();

  if (siblingImages.empty() && !filePath.empty()) {
    loadSiblingImages();
  }
  if (launch != Launch::Single) {
    const bool resumed = launch == Launch::Resumed;
    launch = Launch::Single;
    slideshowIntervalMs = SLIDESHOW.intervalMs();
    // The show stands as the frame does; everything below draws upright for it (the menus stay portrait).
    rotated = SLIDESHOW.orientation != SlideshowSettings::PORTRAIT;
    if (rotated) {
      RenderLock lock;
      renderer.setOrientation(SLIDESHOW.rendererOrientation());
    }
    if (SLIDESHOW.mode == SlideshowSettings::ART && enableArtMode()) {
      if (resumed) {
        // The last collage is back in the framebuffer, without the sleep moon: show it once to clear the moon
        // (HALF: after the power-off the panel has no reliable baseline for a differential update).
        {
          RenderLock lock;
          renderer.displayBuffer(HalDisplay::HALF_REFRESH);
        }
        collageState = CollageState::Shown;
        imageShown = true;
        lastImageShownMs = millis();
      } else {
        startCollage(true);
      }
      return;
    }
    // Start = Random: a shuffled order from the picture shown on.
    if (SLIDESHOW.startMode == SlideshowSettings::RANDOM) shuffleFrom(currentImageIndex);
    // Resumed plain show: draw the picture again; that brings back its gray levels and clears the moon.
  }
  showImage();
}

bool BmpViewerActivity::mayNap() const {
  // Long intervals only, once the picture or collage is complete, nothing is open, no USB power (it keeps the
  // serial link), and 30 s after the last button.
  constexpr unsigned long QUIET_MS = 30000;
  const uint32_t powerSaveFrom =
      SlideshowSettings::INTERVAL_SECONDS[SlideshowSettings::POWER_SAVE_FROM_INTERVAL] * 1000u;
  return isPictureShow() && slideshowIntervalMs >= powerSaveFrom && imageShown && !menuPopup.isActive() &&
         collageState != CollageState::Building && !gpio.isUsbConnected() && millis() - lastInputMs >= QUIET_MS &&
         millis() - lastImageShownMs < slideshowIntervalMs;  // a due change runs first
}

void BmpViewerActivity::nap() {
  if (!powerSaving) {
    // acceptsRemoteInput() turns false, so the page turner's radio is not started again while saving power.
    powerSaving = true;
    if (!bleturner::stopNow(2000)) LOG_ERR("BMP", "Bluetooth did not stop before power saving");
  }
  {
    // The panel keeps the picture without power; the next paint wakes the controller.
    RenderLock lock(RenderLock::Mode::Try);
    if (lock.ownsLock()) display.controllerIdle();
  }
  // Short slices, so a press on the ADC button ladder (not a wake source) is seen between them. The power
  // button wakes at once.
  constexpr uint32_t SLICE_MS = 80;
  // Back to the main loop once a minute, so its battery guard runs during long intervals too.
  constexpr unsigned long MAX_NAP_MS = 60000;
  const unsigned long napStart = millis();
  while (millis() - napStart < MAX_NAP_MS) {
    const unsigned long elapsed = millis() - lastImageShownMs;
    if (elapsed >= slideshowIntervalMs) return;  // time for the next change, still saving power
    if (gpio.rawInputActive()) {
      wakeUp();
      return;
    }
    powerManager.lightSleep(std::min<uint32_t>(SLICE_MS, slideshowIntervalMs - static_cast<uint32_t>(elapsed)));
    delay(1);  // let the idle task run between slices
  }
}

void BmpViewerActivity::wakeUp() {
  powerSaving = false;
  lastInputMs = millis();
  swallowUntilRelease = true;
  // The press only wakes the show: it must not switch the device off or turn a page.
  mappedInput.consumePowerGesture();
}

CollageParams BmpViewerActivity::collageParams() const {
  CollageParams params;
  params.minImages = SLIDESHOW.minImages;
  params.maxImages = SLIDESHOW.maxImages;
  params.heroes = SLIDESHOW.heroes;
  params.pieces = SLIDESHOW.pieces;
  params.coverPercent = SLIDESHOW.coverPercent;
  params.belowPercent = SLIDESHOW.belowPercent;
  params.protectPercent = SLIDESHOW.protectPercent;
  params.maxZoomPercent = SLIDESHOW.maxZoomPercent;
  return params;
}

void BmpViewerActivity::leave() {
  // A running Picture show returns to its menu; a single picture to the folder it came from.
  if (isPictureShow()) {
    activityManager.goToSlideshowMenu();
  } else {
    activityManager.goToFileBrowser(filePath);
  }
}

ScreenshotInfo BmpViewerActivity::getScreenshotInfo() const {
  ScreenshotInfo info;
  // With the menu open the screen shows the menu, not the collage.
  if (!artMode || menuPopup.isActive()) return info;
  // Date and time when the clock is set, else the first free number.
  tm local{};
  if (halClock.localTime(local) && local.tm_year >= 100) {
    snprintf(info.path, sizeof(info.path), "/collages/collage-%04d%02d%02d-%02d%02d%02d.bmp", local.tm_year + 1900,
             local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
  }
  for (int number = 1; (!info.path[0] || Storage.exists(info.path)) && number <= 9999; ++number) {
    snprintf(info.path, sizeof(info.path), "/collages/collage-%04d.bmp", number);
  }
  return info;
}

void BmpViewerActivity::onScreenshotSaved(const char* path) {
  if (menuPopup.isActive()) {
    // The screenshot flash reuses the stored-frame slot, so the copy of the collage under the menu is gone:
    // closing the menu starts a new collage instead.
    collagePageStored = false;
    return;
  }
  if (!artMode) return;
  APP_STATE.lastCollagePath = path;
  if (!APP_STATE.saveToFile()) LOG_ERR("BMP", "Failed to remember the saved collage");
}

void BmpViewerActivity::rememberSlideshow() const {
  // A running show becomes the Picture show: its folder, the picture it got to and its mode.
  if (!isPictureShow()) return;
  std::string folder = FsHelpers::extractFolderPath(filePath);
  const uint8_t mode = artMode ? SlideshowSettings::ART : SlideshowSettings::PLAIN;
  if (SLIDESHOW.folder == folder && SLIDESHOW.lastImage == filePath && SLIDESHOW.mode == mode) return;
  SLIDESHOW.folder = std::move(folder);
  SLIDESHOW.lastImage = filePath;
  SLIDESHOW.mode = mode;
  if (!SLIDESHOW.saveToFile()) LOG_ERR("BMP", "Failed to save the Picture show state");
}

void BmpViewerActivity::showImage() {
  {
    // The Bluetooth radio's start task may release font caches under this lock.
    RenderLock lock;
    drawImage();
  }
  imageShown = true;
  lastImageShownMs = millis();
}

void BmpViewerActivity::drawImage() {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  Rect popupRect{};
  grayImageDrawn = false;
  // No loading popup when the picture is drawn once more for the sleep moon.
  const bool loadingPopup = showImageHints() && !paintSleepMoon;
  if (loadingPopup) {
    popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    GUI.fillPopupProgress(renderer, popupRect, 20);  // Initial 20% progress
  }
  if (FsHelpers::hasPngExtension(filePath) || FsHelpers::hasJpgExtension(filePath)) {
    renderer.clearScreen();
    if (!renderImage()) {
      renderer.clearScreen();
      renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_FILE_OPEN_FAILED));
      const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
      GUI.drawButtonHints(renderer, labels.btn1, "", "", "");
      renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    }
    return;
  }

  HalFile file;
  // 1. Open the BMP file
  if (Storage.openFileForRead("BMP", filePath, file)) {
    Bitmap bitmap(file, true,
                  renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported() &&
                      display.getController() == HalDisplay::Controller::SSD1677);

    // 2. Parse headers to get dimensions
    if (bitmap.parseHeaders() == BmpReaderError::Ok) {
      int x, y;

      if (bitmap.getWidth() > pageWidth || bitmap.getHeight() > pageHeight) {
        float ratio = static_cast<float>(bitmap.getWidth()) / static_cast<float>(bitmap.getHeight());
        const float screenRatio = static_cast<float>(pageWidth) / static_cast<float>(pageHeight);

        if (ratio > screenRatio) {
          // Wider than screen
          x = 0;
          y = std::round((static_cast<float>(pageHeight) - static_cast<float>(pageWidth) / ratio) / 2);
        } else {
          // Taller than screen
          x = std::round((static_cast<float>(pageWidth) - static_cast<float>(pageHeight) * ratio) / 2);
          y = 0;
        }
      } else {
        // Center small images
        x = (pageWidth - bitmap.getWidth()) / 2;
        y = (pageHeight - bitmap.getHeight()) / 2;
      }

      // 4. Prepare Rendering
      bool hasPrevious = (siblingImages.size() > 1 && currentImageIndex > 0);
      bool hasNext = (siblingImages.size() > 1 && currentImageIndex != -1 &&
                      currentImageIndex < static_cast<int>(siblingImages.size()) - 1);

      const auto labels =
          mappedInput.mapLabels(tr(STR_BACK), menuLabel(), (hasPrevious ? "<" : ""), (hasNext ? ">" : ""));

      if (loadingPopup) GUI.fillPopupProgress(renderer, popupRect, 50);

      renderer.clearScreen();
      if (!renderer.drawBitmap(bitmap, x, y, pageWidth, pageHeight, 0, 0)) {
        renderer.clearScreen();
        renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_FILE_OPEN_FAILED));
        renderer.displayBuffer(HalDisplay::HALF_REFRESH);
        return;
      }

      // Draw UI hints on the base layer
      if (showImageHints()) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
      grayImageDrawn = bitmap.hasGreyscale();
      if (bitmap.hasGreyscale()) {
        const bool absolute = renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported();
        if (paintSleepMoon) sleepmoon::draw(renderer, GfxRenderer::BW, absolute);
        if (absolute && !renderer.displayGrayscaleBase(HalDisplay::GrayscaleMode::Absolute)) return;
        if (!absolute) renderer.displayGrayscaleBase(HalDisplay::HALF_REFRESH);
        bool planesReady = true;
        for (const auto mode : {GfxRenderer::GRAYSCALE_LSB, GfxRenderer::GRAYSCALE_MSB}) {
          if (bitmap.rewindToData() != BmpReaderError::Ok) {
            LOG_ERR("BMP", "Failed to rewind bitmap for grayscale rendering");
            planesReady = false;
            break;
          }
          renderer.clearScreen(absolute ? 0xFF : 0x00);
          renderer.setRenderMode(mode);
          if (!renderer.drawBitmap(bitmap, x, y, pageWidth, pageHeight, 0, 0)) {
            planesReady = false;
            break;
          }
          if (showImageHints()) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
          if (paintSleepMoon) sleepmoon::draw(renderer, mode, absolute);
          if (mode == GfxRenderer::GRAYSCALE_LSB) {
            renderer.copyGrayscaleLsbBuffers();
          } else {
            renderer.copyGrayscaleMsbBuffers();
          }
        }
        if (planesReady) renderer.displayGrayBuffer();

        // Rebuild the BW framebuffer for popups and subsequent differential updates.
        renderer.setRenderMode(GfxRenderer::BW);
        renderer.clearScreen();
        if (bitmap.rewindToData() != BmpReaderError::Ok ||
            !renderer.drawBitmap(bitmap, x, y, pageWidth, pageHeight, 0, 0)) {
          LOG_ERR("BMP", "Failed to rewind bitmap to restore the BW framebuffer");
          renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_FILE_OPEN_FAILED));
          planesReady = false;
        }
        if (showImageHints()) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
        if (paintSleepMoon) sleepmoon::draw(renderer, GfxRenderer::BW, absolute);
        renderer.cleanupGrayscaleWithFrameBuffer();
        if (!planesReady) renderer.displayBuffer(HalDisplay::HALF_REFRESH);
      } else {
        renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      }

    } else {
      // Handle file parsing error
      renderer.clearScreen();
      renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_INVALID_BMP_FILE));
      const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
      renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    }

    file.close();
  } else {
    // Handle file open error
    renderer.clearScreen();
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_FILE_OPEN_FAILED));
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
  }
}

void BmpViewerActivity::onExit() {
  Activity::onExit();
  rememberSlideshow();
  // Sleeping with a frame kept on screen (Picture show or Quick Resume): a grayscale picture is drawn once more
  // with the moon in every pass, so it keeps its gray levels; SleepActivity then leaves the frame alone.
  const bool keepPicture = sleepPending && (isPictureShow() || sleepmoon::wanted);
  if (keepPicture && sleepmoon::wanted && !artMode && imageShown && grayImageDrawn) {
    // onExit already runs under the render lock (ActivityManager::exitActivity).
    paintSleepMoon = true;
    drawImage();
    paintSleepMoon = false;
    sleepmoon::drawn = grayImageDrawn;
  }
  imageShown = false;
  slideshowIntervalMs = 0;
  shuffleOrder.clear();
  shuffleOrder.shrink_to_fit();
  menuPopup.dismiss();
  disableArtMode();
  if (collagePageStored) renderer.discardStoredBwBuffer();
  collagePageStored = false;
  // Asleep, the picture stays in the show's orientation, so the sleep moon lands upright in its corner; the
  // device restarts in portrait.
  if (keepPicture) return;
  if (rotated) renderer.setOrientation(GfxRenderer::Portrait);
  rotated = false;
  renderer.clearScreen();
  renderer.displayBuffer(HalDisplay::HALF_REFRESH);
}

bool BmpViewerActivity::saveJpegSleepCover() {
  if (Storage.exists(JPEG_SLEEP_TMP_PXC) && !Storage.remove(JPEG_SLEEP_TMP_PXC)) {
    LOG_ERR("BMP", "Failed to remove previous sleep image pixels");
    return false;
  }
  bool keepBmpTemp = false;
  const ScopedCleanup cleanup{[&keepBmpTemp]() {
    Storage.remove(JPEG_SLEEP_TMP_PXC);
    if (!keepBmpTemp) Storage.remove(CUSTOM_SLEEP_TMP_BMP);
  }};

  JpegToFramebufferConverter decoder;
  ImageDimensions dimensions;
  if (!decoder.getDimensions(filePath, dimensions)) return false;
  auto config = fitImage(dimensions, renderer);
  if (SETTINGS.sleepScreenCoverMode == CrossPointSettings::SLEEP_SCREEN_COVER_MODE::CROP &&
      (dimensions.width > renderer.getScreenWidth() || dimensions.height > renderer.getScreenHeight())) {
    const float ratio = static_cast<float>(dimensions.width) / dimensions.height;
    const float screenRatio = static_cast<float>(renderer.getScreenWidth()) / renderer.getScreenHeight();
    config.x = config.y = 0;
    config.maxWidth = renderer.getScreenWidth();
    config.maxHeight = renderer.getScreenHeight();
    if (ratio > screenRatio) {
      config.sourceCropX = 1.0f - screenRatio / ratio;
    } else {
      config.sourceCropY = 1.0f - ratio / screenRatio;
    }
  }
  config.cachePath = JPEG_SLEEP_TMP_PXC;
  renderer.clearScreen();
  bool cacheWritten;
  if (!decoder.decodeToFramebuffer(filePath, renderer, config, cacheWritten) || !cacheWritten) {
    LOG_ERR("BMP", "Failed to decode sleep image pixels");
    return false;
  }

  HalFile input, output;
  if (!Storage.openFileForRead("BMP", JPEG_SLEEP_TMP_PXC, input)) return false;
  uint16_t width, height;
  if (input.read(&width, sizeof(width)) != sizeof(width) || input.read(&height, sizeof(height)) != sizeof(height) ||
      width != config.maxWidth || height != config.maxHeight) {
    LOG_ERR("BMP", "Invalid sleep image pixels");
    return false;
  }
  const size_t pixelRowBytes = (width + 3) / 4;
  const size_t bmpRowBytes = (width + 15) / 16 * 4;
  if (input.size() != 4 + pixelRowBytes * height) {
    LOG_ERR("BMP", "Incomplete sleep image pixels");
    return false;
  }
  auto row = makeUniqueNoThrow<uint8_t[]>(bmpRowBytes);
  if (!row) {
    LOG_ERR("BMP", "OOM: sleep image row");
    return false;
  }
  if (!Storage.openFileForWrite("BMP", CUSTOM_SLEEP_TMP_BMP, output)) return false;
  BmpHeader header;
  createBmpHeader(&header, width, height, BmpRowOrder::TopDown);
  header.infoHeader.biBitCount = 2;
  header.infoHeader.biClrUsed = header.infoHeader.biClrImportant = 4;
  header.infoHeader.biSizeImage = bmpRowBytes * height;
  header.fileHeader.bfOffBits = sizeof(header) - sizeof(header.colors) + sizeof(GRAYSCALE_PALETTE);
  header.fileHeader.bfSize = header.fileHeader.bfOffBits + header.infoHeader.biSizeImage;
  if (output.write(&header, sizeof(header) - sizeof(header.colors)) != sizeof(header) - sizeof(header.colors) ||
      output.write(GRAYSCALE_PALETTE, sizeof(GRAYSCALE_PALETTE)) != sizeof(GRAYSCALE_PALETTE)) {
    LOG_ERR("BMP", "Failed to write sleep image header");
    return false;
  }
  for (int y = 0; y < height; ++y) {
    if (input.read(row.get(), pixelRowBytes) != pixelRowBytes || output.write(row.get(), bmpRowBytes) != bmpRowBytes) {
      LOG_ERR("BMP", "Failed to write sleep image row %d", y);
      return false;
    }
  }
  if (!output.close()) {
    LOG_ERR("BMP", "Failed to close sleep image");
    return false;
  }
  if (!Storage.replaceFile(CUSTOM_SLEEP_TMP_BMP, CUSTOM_SLEEP_ROOT_BMP)) {
    // ponytail: FAT replacement is not atomic; keep the complete temp for recovery.
    keepBmpTemp = true;
    LOG_ERR("BMP", "Failed to publish sleep image");
    return false;
  }
  return true;
}

void BmpViewerActivity::doSetSleepCover() {
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));

  const bool jpeg = FsHelpers::hasJpgExtension(filePath);
  const bool transparentMode = !jpeg && overlaySleepMode();
  if (!canSetSleepCover()) return;

  const char* destination =
      transparentMode ? (FsHelpers::hasPngExtension(filePath) ? TRANSPARENT_SLEEP_ROOT_PNG : TRANSPARENT_SLEEP_ROOT_BMP)
                      : CUSTOM_SLEEP_ROOT_BMP;
  bool success = filePath == destination;

  if (jpeg) {
    success = saveJpegSleepCover();
  } else if (!success) {
    auto buffer = makeUniqueNoThrow<uint8_t[]>(COPY_BUFFER_SIZE);
    if (!buffer) {
      LOG_ERR("BMP", "OOM: sleep cover copy buffer");
    } else {
      // Copy beside the target and swap in only a complete image, so a failed
      // copy keeps the previous sleep cover instead of a truncated one.
      const std::string tmp = std::string(destination) + ".tmp";
      HalFile inFile, outFile;
      if (Storage.openFileForRead("BMP", filePath, inFile) && Storage.openFileForWrite("BMP", tmp, outFile)) {
        int bytesRead;
        success = true;
        while ((bytesRead = inFile.read(buffer.get(), COPY_BUFFER_SIZE)) > 0) {
          if (outFile.write(buffer.get(), static_cast<size_t>(bytesRead)) != static_cast<size_t>(bytesRead)) {
            success = false;
            break;
          }
        }
        if (bytesRead < 0) success = false;
        outFile.close();
        success = success && Storage.replaceFile(tmp.c_str(), destination);
        if (!success) Storage.remove(tmp.c_str());
      }
    }
  }

  if (success) {
    sleepImageChanged(destination);
    if (!transparentMode) SETTINGS.sleepScreen = CrossPointSettings::SLEEP_SCREEN_MODE::CUSTOM;
    SETTINGS.saveToFile();
    GUI.drawPopup(renderer, tr(STR_DONE));
  } else {
    GUI.drawPopup(renderer, tr(STR_FAILED_LOWER));
  }

  delay(1000);
  showImage();
}

void BmpViewerActivity::shuffleFrom(const int first) {
  shuffleOrder.clear();
  shufflePos = 0;
  const size_t count = siblingImages.size();
  if (count < 2 || count > UINT16_MAX) return;
  shuffleOrder.reserve(count);
  for (size_t i = 0; i < count; ++i) shuffleOrder.push_back(static_cast<uint16_t>(i));
  for (size_t i = count - 1; i > 0; --i) std::swap(shuffleOrder[i], shuffleOrder[esp_random() % (i + 1)]);
  if (first < 0) return;
  const auto at = std::find(shuffleOrder.begin(), shuffleOrder.end(), static_cast<uint16_t>(first));
  if (at != shuffleOrder.end()) std::iter_swap(shuffleOrder.begin(), at);
}

bool BmpViewerActivity::openSibling(const int delta, const bool wrap) {
  const int count = static_cast<int>(siblingImages.size());
  if (currentImageIndex < 0 || count <= 1) {
    return false;
  }
  int nextIndex = currentImageIndex + delta;
  if (wrap) nextIndex = (nextIndex % count + count) % count;
  if (shuffleOrder.size() == siblingImages.size()) {
    // Random order: forward through the round, then a new round that does not start with the picture shown;
    // back through the round, from its first picture to its last.
    if (delta > 0 && ++shufflePos >= shuffleOrder.size()) {
      shuffleFrom(-1);
      if (shuffleOrder[0] == currentImageIndex) std::swap(shuffleOrder[0], shuffleOrder[1]);
    } else if (delta < 0) {
      shufflePos = shufflePos == 0 ? shuffleOrder.size() - 1 : shufflePos - 1;
    }
    nextIndex = shuffleOrder[shufflePos];
  }
  if (nextIndex < 0 || nextIndex >= count) {
    return false;
  }
  currentImageIndex = nextIndex;
  std::string dirPath = FsHelpers::extractFolderPath(filePath);
  if (dirPath.back() != '/') dirPath += "/";
  filePath = dirPath + siblingImages[currentImageIndex];
  showImage();
  return true;
}

void BmpViewerActivity::openMenu() {
  if (!hasMenu()) return;
  // A collage lives only in the framebuffer: keep a copy to put back when the menu closes.
  menuOverCollage = collageState != CollageState::Off;
  if (menuOverCollage) {
    RenderLock lock;
    collagePageStored = renderer.storeBwBuffer();
  }
  showMenu(-1);
}

void BmpViewerActivity::showMenu(const int selected) {
  std::vector<std::string> options;
  std::vector<MenuEntry> entries;
  options.reserve(SLIDESHOW_INTERVAL_COUNT + 4);
  entries.reserve(SLIDESHOW_INTERVAL_COUNT + 4);
  int current = 0;
  const auto add = [&](std::string label, const MenuItem item, const int value) {
    options.push_back(std::move(label));
    entries.push_back({item, static_cast<uint8_t>(value)});
  };

  if (siblingImages.size() > 1 || artMode) {
    add(tr(STR_STATE_OFF), MenuItem::Interval, 0);
    for (int i = 0; i < SlideshowSettings::INTERVAL_COUNT; ++i) {
      if (slideshowIntervalMs != 0 && SLIDESHOW.interval == i) current = static_cast<int>(options.size());
      add(SlideshowSettings::INTERVAL_LABELS[i], MenuItem::Interval, i + 1);
    }
  }
  if (folderHasBmp()) {
    add(labelled(tr(STR_ART_MODE), artMode ? tr(STR_STATE_ON) : tr(STR_STATE_OFF)), MenuItem::ArtMode, 0);
  }
  if (artMode) {
    const bool polaroid = SLIDESHOW.artType == SlideshowSettings::POLAROID;
    add(labelled(tr(STR_ART_TYPE), polaroid ? tr(STR_ART_POLAROID) : tr(STR_ART_COLLAGE)), MenuItem::ArtType, 0);
    const uint8_t artStyle = SLIDESHOW.artStyle();
    const char* style = artStyle == SlideshowSettings::DITHER     ? tr(STR_ART_DITHER)
                        : artStyle == SlideshowSettings::CONTRAST ? tr(STR_FILTER_CONTRAST)
                                                                  : tr(STR_ART_AUTO);
    add(labelled(tr(STR_STYLE), style), MenuItem::ArtStyle, 0);
    const uint8_t artBackground = SLIDESHOW.artBackground();
    const char* background = artBackground == SlideshowSettings::WHITE   ? tr(STR_ART_WHITE)
                             : artBackground == SlideshowSettings::BLACK ? tr(STR_ART_BLACK)
                                                                         : tr(STR_ART_LAYER);
    add(labelled(tr(STR_ART_BACKGROUND), background), MenuItem::ArtBackground, 0);
  } else if (canSetSleepCover()) {
    add(tr(STR_SET_SLEEP_COVER), MenuItem::SleepCover, 0);
  }
  if (options.empty()) return;
  if (selected >= 0) current = std::min(selected, static_cast<int>(options.size()) - 1);

  menuPopup.show(StrId::STR_SLIDESHOW, options, current, [this, entries](const int index) {
    if (index < 0 || index >= static_cast<int>(entries.size())) return;
    const MenuEntry entry = entries[index];
    switch (entry.item) {
      case MenuItem::Interval:
        if (entry.value == 0) {
          slideshowIntervalMs = 0;
        } else {
          SLIDESHOW.interval = static_cast<uint8_t>(entry.value - 1);
          slideshowIntervalMs = SLIDESHOW.intervalMs();
          SLIDESHOW.saveToFile();
        }
        return;
      case MenuItem::ArtMode:
        if (artMode) {
          disableArtMode();
        } else if (!enableArtMode()) {
          return;
        }
        break;
      case MenuItem::ArtType:
        SLIDESHOW.artType = static_cast<uint8_t>((SLIDESHOW.artType + 1) % SlideshowSettings::ART_TYPE_COUNT);
        SLIDESHOW.saveToFile();
        artTypeChanged = true;  // closing the menu starts the other art
        break;
      case MenuItem::ArtStyle:
        SLIDESHOW.artStyle() = static_cast<uint8_t>((SLIDESHOW.artStyle() + 1) % SlideshowSettings::STYLE_COUNT);
        SLIDESHOW.saveToFile();
        break;
      case MenuItem::ArtBackground:
        SLIDESHOW.artBackground() =
            static_cast<uint8_t>((SLIDESHOW.artBackground() + 1) % SlideshowSettings::BACKGROUND_COUNT);
        SLIDESHOW.saveToFile();
        break;
      case MenuItem::SleepCover:
        confirmSleepCover();
        return;
    }
    // Switches stay in the menu so several can be changed in a row.
    showMenu(index);
  });
  requestUpdate();
}

void BmpViewerActivity::closeMenu() {
  rememberSlideshow();
  const bool stored = collagePageStored;
  collagePageStored = false;
  if (!imageShown) {
    // The sleep cover confirmation took over the screen; it redraws the image itself.
    if (stored) renderer.discardStoredBwBuffer();
    return;
  }
  if (artMode) {
    const bool changed = artTypeChanged;
    artTypeChanged = false;
    if (menuOverCollage && stored && !changed) {
      RenderLock lock;
      renderer.restoreBwBuffer(/*resyncPanelBaseline=*/false);
      renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      return;
    }
    // Art mode was just switched on, or the copy did not fit in memory: start on a clean page.
    if (stored) renderer.discardStoredBwBuffer();
    startCollage(true);
    return;
  }
  if (stored) renderer.discardStoredBwBuffer();
  showImage();
}

void BmpViewerActivity::confirmSleepCover() {
  auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_SET_SLEEP_COVER_CONFIRM),
                                                              filePath.substr(filePath.find_last_of('/') + 1));
  if (!confirmation) {
    LOG_ERR("BMP", "OOM: sleep cover confirmation (%zu bytes)", sizeof(ConfirmationActivity));
    return;
  }
  // The confirmation screen covers the image; it is drawn again when the screen returns.
  imageShown = false;
  startActivityForResult(std::move(confirmation), [this](const ActivityResult& result) {
    if (result.isCancelled) {
      showImage();
      return;
    }
    doSetSleepCover();
  });
}

bool BmpViewerActivity::folderHasBmp() const {
  return std::any_of(siblingImages.begin(), siblingImages.end(),
                     [](const std::string& name) { return FsHelpers::hasBmpExtension(name); });
}

bool BmpViewerActivity::enableArtMode() {
  artNames.clear();
  artSizes.clear();
  std::string dirPath = FsHelpers::extractFolderPath(filePath);
  if (dirPath.empty() || dirPath.back() != '/') dirPath += "/";
  int maxWidth = 0;
  int maxRowBytes = 0;
  for (const auto& name : siblingImages) {
    if (artNames.size() >= ART_MAX_IMAGES) break;
    if (!FsHelpers::hasBmpExtension(name)) continue;
    HalFile file;
    if (!Storage.openFileForRead("BMP", dirPath + name, file)) continue;
    Bitmap bitmap(file);
    if (bitmap.parseHeaders() != BmpReaderError::Ok) continue;
    const int width = bitmap.getWidth();
    const int height = bitmap.getHeight();
    if (width <= 0 || width > ART_MAX_WIDTH || height <= 0 || height > UINT16_MAX) continue;
    artNames.push_back(name);
    artSizes.push_back({static_cast<uint16_t>(width), static_cast<uint16_t>(height)});
    maxWidth = std::max(maxWidth, width);
    maxRowBytes = std::max(maxRowBytes, bitmap.getRowBytes());
  }
  if (!artNames.empty()) {
    artRowBuffer = makeUniqueNoThrow<uint8_t[]>(static_cast<size_t>(maxRowBytes));
    artGray = makeUniqueNoThrow<uint8_t[]>(static_cast<size_t>(maxWidth));
    artHistograms = makeUniqueNoThrow<uint16_t[]>(3 * 256);  // one sampled, the best and the runner-up
  }
  if (artNames.empty() || !artRowBuffer || !artGray || !artHistograms) {
    LOG_ERR("BMP", "Art mode unavailable: %zu usable BMPs", artNames.size());
    disableArtMode();
    return false;
  }
  artMode = true;
  return true;
}

void BmpViewerActivity::disableArtMode() {
  artMode = false;
  collageState = CollageState::Off;
  artNames.clear();
  artNames.shrink_to_fit();
  artSizes.clear();
  artSizes.shrink_to_fit();
  artRowBuffer.reset();
  artGray.reset();
  artHistograms.reset();
}

void BmpViewerActivity::startCollage(const bool blank) {
  if (!artMode || artSizes.empty()) return;
  polaroidWall = SLIDESHOW.artType == SlideshowSettings::POLAROID;
  if (polaroidWall) {
    PolaroidParams params;
    params.minCount = SLIDESHOW.polaroidMin;
    params.maxCount = SLIDESHOW.polaroidMax;
    params.maxTiltDegrees = SLIDESHOW.polaroidTilt;
    params.fasteners = SLIDESHOW.polaroidFasteners;
    polaroids.begin(renderer.getScreenWidth(), renderer.getScreenHeight(), artSizes.data(), artSizes.size(),
                    esp_random(), params);
  } else {
    planner.begin(renderer.getScreenWidth(), renderer.getScreenHeight(), artSizes.data(), artSizes.size(), esp_random(),
                  collageParams());
  }
  collageBlank = blank || SLIDESHOW.artBackground() != SlideshowSettings::LAYER;
  firstSnippet = true;
  collageIndex = 0;
  collageState = CollageState::Building;
  imageShown = true;
}

namespace {
struct GraySplit {
  int threshold;   // gray values up to here turn black
  float strength;  // 0..1: how cleanly the histogram splits into dark and light (Otsu's eta)
};

// Otsu's method: the threshold that best separates the histogram into two classes.
GraySplit splitGrays(const uint16_t* histogram);

// Contrast (true, with the black threshold) or dither for a piece with this histogram and spread: the style's
// choice, in Auto contrast where the piece splits cleanly into dark and light, and now and then a roll of the
// dice instead (about one piece in five, contrast only where it has enough light and dark to hold a shape).
bool pickContrast(const uint8_t style, const uint16_t* histogram, const int spread, const uint32_t seed,
                  int& threshold) {
  bool contrast = style == SlideshowSettings::CONTRAST;
  if (style == SlideshowSettings::AUTO) {
    const GraySplit split = splitGrays(histogram);
    contrast = split.strength >= 0.72f && spread >= 28;
    const uint32_t dice = collageHash(seed ^ 0xA5C3E1F7u);
    if (dice % 100 < 20) contrast = ((dice >> 8) & 1) && spread >= 12;
  }
  threshold = 127;
  if (contrast && spread >= 6) threshold = splitGrays(histogram).threshold;
  return contrast;
}

GraySplit splitGrays(const uint16_t* histogram) {
  uint32_t total = 0;
  uint32_t sumAll = 0;
  for (int i = 0; i < 256; ++i) {
    total += histogram[i];
    sumAll += static_cast<uint32_t>(i) * histogram[i];
  }
  if (total == 0) return {127, 0.0f};
  const float mean = static_cast<float>(sumAll) / static_cast<float>(total);
  float variance = 0;
  for (int i = 0; i < 256; ++i) {
    const float d = static_cast<float>(i) - mean;
    variance += d * d * static_cast<float>(histogram[i]);
  }
  float best = 0;
  int threshold = 127;
  uint32_t weightBelow = 0;
  uint32_t sumBelow = 0;
  for (int t = 0; t < 255; ++t) {
    weightBelow += histogram[t];
    sumBelow += static_cast<uint32_t>(t) * histogram[t];
    if (weightBelow == 0) continue;
    const uint32_t weightAbove = total - weightBelow;
    if (weightAbove == 0) break;
    const float meanBelow = static_cast<float>(sumBelow) / static_cast<float>(weightBelow);
    const float meanAbove = static_cast<float>(sumAll - sumBelow) / static_cast<float>(weightAbove);
    const float between = static_cast<float>(weightBelow) * static_cast<float>(weightAbove) * (meanBelow - meanAbove) *
                          (meanBelow - meanAbove);
    if (between > best) {
      best = between;
      threshold = t;
    }
  }
  return {threshold, variance > 0 ? best / (static_cast<float>(total) * variance) : 0.0f};
}
}  // namespace

void BmpViewerActivity::stepCollage() {
  RenderLock lock;
  const int total = polaroidWall ? polaroids.size() : planner.size();
  if (collageIndex >= total) {
    // A clean refresh once the collage is complete clears the ghosting of the fast refreshes.
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    collageState = CollageState::Shown;
    lastImageShownMs = millis();
    return;
  }
  const bool clean = firstSnippet && collageBlank;
  if (clean) renderer.clearScreen(SLIDESHOW.artBackground() == SlideshowSettings::BLACK ? 0x00 : 0xFF);
  const auto drawNext = [this] {
    const bool drawn = polaroidWall ? drawPolaroid(collageIndex) : drawSnippet(collageIndex);
    if (!drawn) {
      const uint16_t image = polaroidWall ? polaroids.at(collageIndex).image : planner.at(collageIndex).image;
      LOG_ERR("BMP", "Art piece from %s failed", artNames[image].c_str());
    }
    ++collageIndex;
  };
  drawNext();
  // Two small collage pieces share one refresh to keep the pace.
  if (!polaroidWall && planner.isSmall(collageIndex - 1) && collageIndex < total && planner.isSmall(collageIndex)) {
    drawNext();
  }
  renderer.displayBuffer(clean ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstSnippet = false;
}

uint8_t BmpViewerActivity::sampleRegion(const Bitmap& bitmap, const CollageSnippet& region, uint16_t* histogram,
                                        int& spread, int& detail) const {
  // A coarse grid of the region's pixels: enough for brightness and a threshold, cheap on SD reads.
  // Detail is the mean step between neighbouring samples in a row: high for faces, leaves or a village,
  // low for sky, a wall or a lawn, however much the region spans from dark to light.
  constexpr int SAMPLE_ROWS = 6;
  constexpr int SAMPLE_COLUMNS = 48;
  std::fill(histogram, histogram + 256, 0);
  uint32_t count = 0;
  uint32_t sum = 0;
  uint32_t sumSquares = 0;
  uint32_t steps = 0;
  uint32_t stepSum = 0;
  for (int r = 0; r < SAMPLE_ROWS; ++r) {
    const int ly = (region.height - 1) * (2 * r + 1) / (2 * SAMPLE_ROWS);
    const int row = std::min(bitmap.getHeight() - 1,
                             static_cast<int>((region.srcY + static_cast<int64_t>(ly) * region.step) >> 16));
    if (bitmap.readRowGray(row, artGray.get(), artRowBuffer.get()) != BmpReaderError::Ok) continue;
    int previous = 0;
    for (int c = 0; c < SAMPLE_COLUMNS; ++c) {
      const int lx = (region.width - 1) * (2 * c + 1) / (2 * SAMPLE_COLUMNS);
      const int column = std::min(bitmap.getWidth() - 1,
                                  static_cast<int>((region.srcX + static_cast<int64_t>(lx) * region.step) >> 16));
      const uint8_t value = artGray[column];
      if (c > 0) {
        stepSum += static_cast<uint32_t>(std::abs(static_cast<int>(value) - previous));
        ++steps;
      }
      previous = value;
      ++histogram[value];
      ++count;
      sum += value;
      sumSquares += static_cast<uint32_t>(value) * value;
    }
  }
  detail = steps ? static_cast<int>(stepSum / steps) : 0;
  if (count == 0) {
    spread = 0;
    return 128;
  }
  const uint32_t mean = sum / count;
  const uint32_t meanSquares = sumSquares / count;
  spread = static_cast<int>(std::sqrt(static_cast<float>(meanSquares > mean * mean ? meanSquares - mean * mean : 0)));
  return static_cast<uint8_t>(mean);
}

bool BmpViewerActivity::drawSnippet(const int index) {
  std::string path = FsHelpers::extractFolderPath(filePath);
  if (path.empty() || path.back() != '/') path += "/";
  path += artNames[planner.at(index).image];
  HalFile file;
  if (!Storage.openFileForRead("BMP", path, file)) return false;
  Bitmap bitmap(file);
  if (bitmap.parseHeaders() != BmpReaderError::Ok) return false;
  const int imageWidth = bitmap.getWidth();
  const int imageHeight = bitmap.getHeight();

  // Of a few candidate regions around the thirds lines (see CollagePlanner::region), take the one with the most
  // detail and contrast that evens out dark and light with the neighbours and repeats no part of the same image
  // already on screen.
  uint16_t* histogram = artHistograms.get();
  uint16_t* bestHistogram = histogram + 256;
  const int target = planner.neighbourBrightness(index);
  CollageSnippet best = planner.at(index);
  int bestSpread = 0;
  uint8_t bestMean = 128;
  int bestScore = INT32_MAX;
  for (int candidate = 0; candidate < CollagePlanner::REGION_CANDIDATES; ++candidate) {
    CollageSnippet region{};
    planner.region(index, candidate, region);
    int spread = 0;
    int detail = 0;
    const uint8_t mean = sampleRegion(bitmap, region, histogram, spread, detail);
    const int balance = target < 0 ? -spread / 4 : std::abs((mean + target) / 2 - 128);
    const int score = balance - spread / 4 - detail + planner.repeatPermille(index, region) / 8;
    if (score < bestScore) {
      bestScore = score;
      best = region;
      bestSpread = spread;
      bestMean = mean;
      std::copy(histogram, histogram + 256, bestHistogram);
    }
  }

  int threshold = 127;
  const bool contrast = pickContrast(SLIDESHOW.style, bestHistogram, bestSpread, planner.at(index).seed, threshold);
  planner.accept(index, best, bestMean);
  const CollageSnippet& s = planner.at(index);

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int lastRow = s.height - 1;
  const int margins[4] = {collageMargin(s, 0), collageMargin(s, 1), collageMargin(s, 2), collageMargin(s, 3)};
  // Rows this close to the top or bottom need the per-column tear and margin checks.
  constexpr int EDGE_BAND = COLLAGE_TEAR_MAX + 8;
  uint8_t* gray = artGray.get();

  DirectPixelWriter writer;
  writer.init(renderer);
  int loadedRow = -1;
  const int yEnd = std::min(screenHeight, s.y + s.height + COLLAGE_SHADOW);
  for (int py = std::max<int>(0, s.y); py < yEnd; ++py) {
    const int ly = py - s.y;
    const bool paperRow = ly < s.height;
    const int left = paperRow ? collageTear(s.seed, 0, ly) : 0;
    const int right = paperRow ? s.width - 1 - collageTear(s.seed, 1, ly) : -1;
    const int sy = ly - COLLAGE_SHADOW;
    const bool shadowRow = SLIDESHOW.shadow && sy >= 0 && sy < s.height;
    const int shadowLeft = shadowRow ? collageTear(s.seed, 0, sy) + COLLAGE_SHADOW : 0;
    const int shadowRight = shadowRow ? s.width - 1 - collageTear(s.seed, 1, sy) + COLLAGE_SHADOW : -1;
    const int from = std::min(paperRow ? left : INT32_MAX, shadowRow ? shadowLeft : INT32_MAX);
    const int to = std::max(right, shadowRight);
    if (from > to) continue;
    if (paperRow) {
      const int row = std::min(imageHeight - 1, static_cast<int>((s.srcY + static_cast<int64_t>(ly) * s.step) >> 16));
      if (row != loadedRow) {
        if (bitmap.readRowGray(row, gray, artRowBuffer.get()) != BmpReaderError::Ok) return false;
        loadedRow = row;
      }
    }
    const bool nearEdge = ly < EDGE_BAND || ly > lastRow - EDGE_BAND;
    const bool shadowNearEdge = sy < EDGE_BAND || sy > lastRow - EDGE_BAND;
    const int xFrom = std::max(0, s.x + from);
    const int xTo = std::min(screenWidth - 1, s.x + to);
    writer.beginRow(py);
    int64_t sourceX = s.srcX + static_cast<int64_t>(xFrom - s.x) * s.step;
    for (int px = xFrom; px <= xTo; ++px, sourceX += s.step) {
      const int lx = px - s.x;
      if (paperRow && lx >= left && lx <= right) {
        int top = 0;
        int bottom = lastRow;
        if (nearEdge) {
          top = collageTear(s.seed, 2, lx);
          bottom = lastRow - collageTear(s.seed, 3, lx);
        }
        if (ly >= top && ly <= bottom) {
          const int toLeft = lx - left;
          const int toRight = right - lx;
          const int toTop = ly - top;
          const int toBottom = bottom - ly;
          bool white = toLeft < margins[0] || toRight < margins[1] || toTop < margins[2] || toBottom < margins[3];
          // Paper fibres: the margin frays by a pixel here and there.
          if (!white &&
              (toLeft == margins[0] || toRight == margins[1] || toTop == margins[2] || toBottom == margins[3])) {
            white =
                (collageHash(s.seed ^ (static_cast<uint32_t>(lx) * 131u + static_cast<uint32_t>(ly) * 977u)) & 3) == 0;
          }
          bool black = false;
          if (!white) {
            const uint8_t value = gray[std::min(imageWidth - 1, static_cast<int>(sourceX >> 16))];
            black = contrast ? value <= threshold : value < bayer4x4[py & 3][px & 3] * 16 + 8;
          }
          writer.writePixel(px, black ? 0 : 3, /*writeWhiteInBw=*/true);
          continue;
        }
      }
      // Drop shadow: a 50 % dot pattern darkening whatever lies below and right of the paper.
      if (shadowRow && lx >= shadowLeft && lx <= shadowRight && ((px + py) & 1) == 0) {
        const int sx = lx - COLLAGE_SHADOW;
        const bool inside =
            !shadowNearEdge || (sy >= collageTear(s.seed, 2, sx) && sy <= lastRow - collageTear(s.seed, 3, sx));
        if (inside) writer.writePixel(px, 0);
      }
    }
  }
  return true;
}

bool BmpViewerActivity::drawPolaroid(const int index) {
  std::string path = FsHelpers::extractFolderPath(filePath);
  if (path.empty() || path.back() != '/') path += "/";
  path += artNames[polaroids.at(index).image];
  HalFile file;
  if (!Storage.openFileForRead("BMP", path, file)) return false;
  Bitmap bitmap(file);
  if (bitmap.parseHeaders() != BmpReaderError::Ok) return false;
  const int imageWidth = bitmap.getWidth();
  const int imageHeight = bitmap.getHeight();

  // Of the random square windows, usually the one with the most detail and contrast, sometimes the runner-up, so
  // the same picture shows different parts on different walls.
  uint16_t* histogram = artHistograms.get();
  uint16_t* bestHistogram = histogram + 256;
  uint16_t* secondHistogram = histogram + 512;
  CollageSnippet best{};
  CollageSnippet second{};
  polaroids.region(index, 0, best);
  second = best;
  int bestSpread = 0;
  int secondSpread = 0;
  int bestScore = INT32_MAX;
  int secondScore = INT32_MAX;
  for (int candidate = 0; candidate < PolaroidPlanner::REGION_CANDIDATES; ++candidate) {
    CollageSnippet region{};
    polaroids.region(index, candidate, region);
    int spread = 0;
    int detail = 0;
    sampleRegion(bitmap, region, histogram, spread, detail);
    const int score = -spread / 4 - detail;
    if (score < bestScore) {
      secondScore = bestScore;
      second = best;
      secondSpread = bestSpread;
      std::copy(bestHistogram, bestHistogram + 256, secondHistogram);
      bestScore = score;
      best = region;
      bestSpread = spread;
      std::copy(histogram, histogram + 256, bestHistogram);
    } else if (score < secondScore) {
      secondScore = score;
      second = region;
      secondSpread = spread;
      std::copy(histogram, histogram + 256, secondHistogram);
    }
  }
  const bool runnerUp = secondScore != INT32_MAX && collageHash(polaroids.at(index).seed ^ 0x2F6B1E93u) % 3 == 0;
  polaroids.accept(index, runnerUp ? second : best);
  const Polaroid& p = polaroids.at(index);
  int threshold = 127;
  const bool contrast = pickContrast(SLIDESHOW.polaroidStyle, runnerUp ? secondHistogram : bestHistogram,
                                     runnerUp ? secondSpread : bestSpread, p.seed, threshold);

  // The photo at its on-screen size, 4 bits per pixel (at most 32 KB), so it can be drawn tilted.
  const int side = p.photo;
  const auto photo = makeUniqueNoThrow<uint8_t[]>((static_cast<size_t>(side) * side + 1) / 2);
  if (!photo) {
    LOG_ERR("BMP", "OOM: Polaroid photo of %d px", side);
    return false;
  }
  uint8_t* gray = artGray.get();
  int loadedRow = -1;
  for (int v = 0; v < side; ++v) {
    const int row = std::min(imageHeight - 1, static_cast<int>((p.srcY + static_cast<int64_t>(v) * p.step) >> 16));
    if (row != loadedRow) {
      if (bitmap.readRowGray(row, gray, artRowBuffer.get()) != BmpReaderError::Ok) return false;
      loadedRow = row;
    }
    int64_t sourceX = p.srcX;
    for (int u = 0; u < side; ++u, sourceX += p.step) {
      const uint8_t level = gray[std::min(imageWidth - 1, static_cast<int>(sourceX >> 16))] >> 4;
      const int at = v * side + u;
      if (at & 1) {
        photo[at >> 1] |= static_cast<uint8_t>(level << 4);
      } else {
        photo[at >> 1] = level;
      }
    }
  }

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int shadow = SLIDESHOW.polaroidShadow ? COLLAGE_SHADOW : 0;
  // Frame coordinates in Q16 for a screen pixel: local = R^-1 * (screen - centre), shifted to the frame's corner.
  const int32_t c = p.cos16;
  const int32_t s = p.sin16;
  const int32_t frameW = static_cast<int32_t>(p.width) << 16;
  const int32_t frameH = static_cast<int32_t>(p.height) << 16;
  const auto inFrame = [&](const int32_t fx, const int32_t fy) {
    return fx >= 0 && fx < frameW && fy >= 0 && fy < frameH;
  };
  // The shadow is the frame moved down and right: its frame coordinates differ by a constant.
  const int32_t shadowFx = -shadow * (c + s);
  const int32_t shadowFy = -shadow * (c - s);

  DirectPixelWriter writer;
  writer.init(renderer);
  const int x0 = std::max(0, p.cx - p.halfW - 1);
  const int x1 = std::min(screenWidth - 1, p.cx + p.halfW + shadow + 1);
  const int y0 = std::max(0, p.cy - p.halfH - 1);
  const int y1 = std::min(screenHeight - 1, p.cy + p.halfH + shadow + 1);
  for (int py = y0; py <= y1; ++py) {
    writer.beginRow(py);
    const int dy = py - p.cy;
    const int dx = x0 - p.cx;
    int32_t fx = dx * c + dy * s + (frameW >> 1);
    int32_t fy = -dx * s + dy * c + (frameH >> 1);
    for (int px = x0; px <= x1; ++px, fx += c, fy -= s) {
      if (inFrame(fx, fy)) {
        const int u = (fx >> 16) - p.border;
        const int v = (fy >> 16) - p.border;
        bool black;
        if (u >= 0 && u < side && v >= 0 && v < side) {
          const int at = v * side + u;
          const int value = ((photo[at >> 1] >> ((at & 1) * 4)) & 15) * 17;
          black = contrast ? value <= threshold : value < bayer4x4[py & 3][px & 3] * 16 + 8;
        } else {
          // White paper with a thin outline.
          const int lx = fx >> 16;
          const int ly = fy >> 16;
          black = lx == 0 || ly == 0 || lx == p.width - 1 || ly == p.height - 1;
        }
        writer.writePixel(px, black ? 0 : 3, /*writeWhiteInBw=*/true);
      } else if (shadow && ((px + py) & 1) == 0 && inFrame(fx + shadowFx, fy + shadowFy)) {
        writer.writePixel(px, 0);
      }
    }
  }

  // Tape across the top edge, or a pin in the top border; their centres in screen coordinates.
  const auto toScreen = [&](const int localX, const int localY, int& x, int& y) {
    x = p.cx + static_cast<int>((static_cast<int64_t>(localX) * c - static_cast<int64_t>(localY) * s) >> 16);
    y = p.cy + static_cast<int>((static_cast<int64_t>(localX) * s + static_cast<int64_t>(localY) * c) >> 16);
  };
  if (p.fastener == PolaroidFastener::Tape) {
    int tx = 0;
    int ty = 0;
    toScreen(0, -p.height / 2, tx, ty);
    const int tapeW = p.width * 35 / 100;
    const int tapeH = std::max(6, p.width * 9 / 100);
    const int reach = (tapeW + tapeH) / 2 + 1;
    const int32_t tc = p.tapeCos16;
    const int32_t ts = p.tapeSin16;
    for (int py = std::max(0, ty - reach); py <= std::min(screenHeight - 1, ty + reach); ++py) {
      writer.beginRow(py);
      for (int px = std::max(0, tx - reach); px <= std::min(screenWidth - 1, tx + reach); ++px) {
        const int32_t along = (px - tx) * tc + (py - ty) * ts;
        const int32_t across = -(px - tx) * ts + (py - ty) * tc;
        if (std::abs(across) >= (tapeH << 15)) continue;
        // Torn ends: each row of the strip ends a few pixels earlier or later.
        const uint32_t row = static_cast<uint32_t>((across >> 16) + 64) * 2654435761u;
        const int32_t fray = static_cast<int32_t>(collageHash(p.seed ^ row ^ (along < 0 ? 0x55u : 0xAAu)) & 3) << 16;
        if (std::abs(along) >= (tapeW << 15) - fray) continue;
        // Matte tape: light, with a sparse dot pattern and darker long edges.
        const bool edge = std::abs(across) >= ((tapeH << 15) - (1 << 16));
        const bool black = edge ? ((px + py) & 1) == 0 : ((px & 1) == 0 && (py & 3) == 0);
        writer.writePixel(px, black ? 0 : 3, /*writeWhiteInBw=*/true);
      }
    }
  } else if (p.fastener == PolaroidFastener::Pin) {
    int cx = 0;
    int cy = 0;
    toScreen(0, -p.height / 2 + p.border, cx, cy);
    const int r = std::max(4, p.width * 45 / 1000);
    const int highlight = std::max(1, r / 4);
    for (int py = std::max(0, cy - r - 1); py <= std::min(screenHeight - 1, cy + r + 3); ++py) {
      writer.beginRow(py);
      for (int px = std::max(0, cx - r - 1); px <= std::min(screenWidth - 1, cx + r + 3); ++px) {
        const int dx = px - cx;
        const int dy = py - cy;
        if (dx * dx + dy * dy <= r * r) {
          const int hx = dx + r / 3;
          const int hy = dy + r / 3;
          writer.writePixel(px, hx * hx + hy * hy <= highlight * highlight ? 3 : 0, /*writeWhiteInBw=*/true);
        } else if ((dx - 2) * (dx - 2) + (dy - 2) * (dy - 2) <= r * r && ((px + py) & 1) == 0) {
          writer.writePixel(px, 0);  // the pin's shadow
        }
      }
    }
  }
  return true;
}

void BmpViewerActivity::handleCollageInput() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    leave();
    return;
  }
  int touchX = 0;
  int touchY = 0;
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenLongPress(touchX, touchY)) {
    openMenu();
    return;
  }
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Left || swipe == MappedInputManager::SwipeDir::Right ||
      mappedInput.wasReleased(MappedInputManager::Button::Left) ||
      mappedInput.wasReleased(MappedInputManager::Button::Up) ||
      mappedInput.wasReleased(MappedInputManager::Button::Right) ||
      mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    // Any page turn starts the next collage, also in the middle of one.
    startCollage(false);
    return;
  }
  if (collageState == CollageState::Building) {
    stepCollage();
  } else if (slideshowIntervalMs != 0 && millis() - lastImageShownMs >= slideshowIntervalMs) {
    startCollage(false);
  }
}

void BmpViewerActivity::render(RenderLock&&) {
  // Images and collages are drawn on the loop task; only the menu is painted over them here, in portrait like
  // every other menu.
  const auto orientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Portrait);
  menuPopup.processRender(renderer, mappedInput);
  renderer.setOrientation(orientation);
}

void BmpViewerActivity::loop() {
  // Keep CPU awake/polling so 1st click works
  Activity::loop();

  if (swallowUntilRelease) {
    // Ignore the waking press until every button is up again (its release frame included).
    if (!gpio.rawInputActive()) swallowUntilRelease = false;
    return;
  }
  if (gpio.wasAnyPressed() || gpio.wasAnyReleased() || mappedInput.hasRemoteClick()) {
    lastInputMs = millis();
    if (powerSaving) {
      wakeUp();
      return;
    }
  }
  if (mayNap()) {
    nap();
    return;
  }

  if (menuPopup.isActive()) {
    menuPopup.handleInput(mappedInput, [this] { requestUpdate(); });
    if (!menuPopup.isActive()) closeMenu();
    return;
  }

  if (artMode) {
    handleCollageInput();
    return;
  }

  if (slideshowIntervalMs != 0 && millis() - lastImageShownMs >= slideshowIntervalMs) {
    // A single image or a failed step waits a full interval before the next try.
    if (!openSibling(1, true)) lastImageShownMs = millis();
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    leave();
    return;
  }

  const auto swipe = mappedInput.wasSwipe();
  // A Picture show loops: after the last picture comes the first again, also when paging by hand.
  const bool loopFolder = isPictureShow();
  if (swipe == MappedInputManager::SwipeDir::Left) {
    openSibling(1, loopFolder);
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Right) {
    openSibling(-1, loopFolder);
    return;
  }

  // Touch boards draw no button hints; long-press stands in for Confirm, as for file browser actions.
  int touchX = 0;
  int touchY = 0;
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenLongPress(touchX, touchY)) {
    openMenu();
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Left) ||
      mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    openSibling(-1, loopFolder);
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Right) ||
      mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    openSibling(1, loopFolder);
    return;
  }
}

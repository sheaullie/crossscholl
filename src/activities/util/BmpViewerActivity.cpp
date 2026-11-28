#include "BmpViewerActivity.h"

#include <Bitmap.h>
#include <Epub/converters/DirectPixelWriter.h>
#include <Epub/converters/DitherUtils.h>
#include <Epub/converters/JpegToFramebufferConverter.h>
#include <Epub/converters/PngToFramebufferConverter.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <esp_random.h>

#include <algorithm>
#include <iterator>

#include "CrossPointSettings.h"
#include "activities/util/ConfirmationActivity.h"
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

struct SlideshowInterval {
  uint32_t ms;
  const char* label;  // nullptr: the translated "Off"
};
constexpr SlideshowInterval SLIDESHOW_INTERVALS[] = {
    {0, nullptr},      {10000, "10 s"},    {30000, "30 s"},  {60000, "1 min"},
    {300000, "5 min"}, {900000, "15 min"}, {3600000, "1 h"},
};
constexpr int SLIDESHOW_INTERVAL_COUNT = static_cast<int>(std::size(SLIDESHOW_INTERVALS));

// Art mode bounds: the row buffers stay at most 8 KiB + 2 KiB, the name list at a few KiB.
constexpr int ART_MAX_WIDTH = 2048;
constexpr size_t ART_MAX_IMAGES = 256;

enum class MenuItem : uint8_t { Interval, ArtMode, ArtStyle, ArtBackground, SleepCover };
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

BmpViewerActivity::BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string path)
    : Activity("BmpViewer", renderer, mappedInput), filePath(std::move(path)) {}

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

  if (siblingImages.empty() && !filePath.empty()) {
    loadSiblingImages();
  }
  showImage();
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
  if (showImageHints()) {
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

      if (showImageHints()) GUI.fillPopupProgress(renderer, popupRect, 50);

      renderer.clearScreen();
      if (!renderer.drawBitmap(bitmap, x, y, pageWidth, pageHeight, 0, 0)) {
        renderer.clearScreen();
        renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_FILE_OPEN_FAILED));
        renderer.displayBuffer(HalDisplay::HALF_REFRESH);
        return;
      }

      // Draw UI hints on the base layer
      if (showImageHints()) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
      if (bitmap.hasGreyscale()) {
        const bool absolute = renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported();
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
  imageShown = false;
  slideshowIntervalMs = 0;
  menuPopup.dismiss();
  disableArtMode();
  if (collagePageStored) renderer.discardStoredBwBuffer();
  collagePageStored = false;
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

bool BmpViewerActivity::openSibling(const int delta, const bool wrap) {
  const int count = static_cast<int>(siblingImages.size());
  if (currentImageIndex < 0 || count <= 1) {
    return false;
  }
  int nextIndex = currentImageIndex + delta;
  if (wrap) nextIndex = (nextIndex % count + count) % count;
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
    for (int i = 0; i < SLIDESHOW_INTERVAL_COUNT; ++i) {
      if (SLIDESHOW_INTERVALS[i].ms == slideshowIntervalMs) current = static_cast<int>(options.size());
      add(SLIDESHOW_INTERVALS[i].label ? SLIDESHOW_INTERVALS[i].label : tr(STR_STATE_OFF), MenuItem::Interval, i);
    }
  }
  if (folderHasBmp()) {
    add(labelled(tr(STR_ART_MODE), artMode ? tr(STR_STATE_ON) : tr(STR_STATE_OFF)), MenuItem::ArtMode, 0);
  }
  if (artMode) {
    add(labelled(tr(STR_STYLE), artContrast ? tr(STR_FILTER_CONTRAST) : tr(STR_ART_DITHER)), MenuItem::ArtStyle, 0);
    add(labelled(tr(STR_ART_BACKGROUND), artBlankPage ? tr(STR_ART_BLANK) : tr(STR_ART_LAYER)), MenuItem::ArtBackground,
        0);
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
        slideshowIntervalMs = SLIDESHOW_INTERVALS[entry.value].ms;
        return;
      case MenuItem::ArtMode:
        if (artMode) {
          disableArtMode();
        } else if (!enableArtMode()) {
          return;
        }
        break;
      case MenuItem::ArtStyle:
        artContrast = !artContrast;
        break;
      case MenuItem::ArtBackground:
        artBlankPage = !artBlankPage;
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
  const bool stored = collagePageStored;
  collagePageStored = false;
  if (!imageShown) {
    // The sleep cover confirmation took over the screen; it redraws the image itself.
    if (stored) renderer.discardStoredBwBuffer();
    return;
  }
  if (artMode) {
    if (menuOverCollage && stored) {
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
  }
  if (artNames.empty() || !artRowBuffer || !artGray) {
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
}

void BmpViewerActivity::startCollage(const bool blank) {
  if (!artMode || artSizes.empty()) return;
  planner.begin(renderer.getScreenWidth(), renderer.getScreenHeight(), artSizes.data(), artSizes.size(), esp_random());
  collageBlank = blank || artBlankPage;
  firstSnippet = true;
  collageState = CollageState::Building;
  imageShown = true;
}

void BmpViewerActivity::stepCollage() {
  CollageSnippet snippet{};
  RenderLock lock;
  if (!planner.next(snippet)) {
    // A clean refresh once the collage is complete clears the ghosting of the fast refreshes.
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    collageState = CollageState::Shown;
    lastImageShownMs = millis();
    return;
  }
  if (firstSnippet && collageBlank) renderer.clearScreen();
  if (!drawSnippet(snippet)) LOG_ERR("BMP", "Collage snippet from %s failed", artNames[snippet.image].c_str());
  renderer.displayBuffer(firstSnippet && collageBlank ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstSnippet = false;
}

bool BmpViewerActivity::drawSnippet(const CollageSnippet& snippet) {
  std::string path = FsHelpers::extractFolderPath(filePath);
  if (path.empty() || path.back() != '/') path += "/";
  path += artNames[snippet.image];
  HalFile file;
  if (!Storage.openFileForRead("BMP", path, file)) return false;
  Bitmap bitmap(file);
  if (bitmap.parseHeaders() != BmpReaderError::Ok) return false;
  const int imageWidth = bitmap.getWidth();
  const int imageHeight = bitmap.getHeight();

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int yStart = std::max<int>(0, snippet.y);
  const int yEnd = std::min(screenHeight, snippet.y + snippet.height);
  const int lastRow = snippet.height - 1;
  const int edgeBand = COLLAGE_TEAR_MAX + snippet.border;
  const uint32_t seed = snippet.tearSeed;
  uint8_t* gray = artGray.get();

  DirectPixelWriter writer;
  writer.init(renderer);
  int loadedRow = -1;
  for (int py = yStart; py < yEnd; ++py) {
    const int ly = py - snippet.y;
    const int left = collageTear(seed, 0, ly);
    const int right = snippet.width - 1 - collageTear(seed, 1, ly);
    // Only rows near the top and bottom edge need the per-column tear.
    const bool nearEdge = ly < edgeBand || ly > lastRow - edgeBand;
    const int sourceRow =
        std::min(imageHeight - 1, static_cast<int>((snippet.srcY + static_cast<int64_t>(ly) * snippet.step) >> 16));
    if (sourceRow != loadedRow) {
      if (bitmap.readRowGray(sourceRow, gray, artRowBuffer.get()) != BmpReaderError::Ok) return false;
      loadedRow = sourceRow;
    }
    writer.beginRow(py);
    const int xFrom = std::max(0, snippet.x + left);
    const int xTo = std::min(screenWidth - 1, snippet.x + right);
    int64_t sourceX = snippet.srcX + static_cast<int64_t>(xFrom - snippet.x) * snippet.step;
    for (int px = xFrom; px <= xTo; ++px, sourceX += snippet.step) {
      const int lx = px - snippet.x;
      int distance = std::min(lx - left, right - lx);
      if (nearEdge) {
        const int top = collageTear(seed, 2, lx);
        const int bottom = lastRow - collageTear(seed, 3, lx);
        if (ly < top || ly > bottom) continue;
        distance = std::min({distance, ly - top, bottom - ly});
      }
      bool black = false;
      if (distance >= snippet.border) {
        const uint8_t value = gray[std::min(imageWidth - 1, static_cast<int>(sourceX >> 16))];
        black = artContrast ? value < 128 : value < bayer4x4[py & 3][px & 3] * 16 + 8;
      }
      writer.writePixel(px, black ? 0 : 3, /*writeWhiteInBw=*/true);
    }
  }
  return true;
}

void BmpViewerActivity::handleCollageInput() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    activityManager.goToFileBrowser(filePath);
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
  // Images and collages are drawn on the loop task; only the menu is painted over them here.
  menuPopup.processRender(renderer, mappedInput);
}

void BmpViewerActivity::loop() {
  // Keep CPU awake/polling so 1st click works
  Activity::loop();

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
    activityManager.goToFileBrowser(filePath);
    return;
  }

  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Left) {
    openSibling(1, false);
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Right) {
    openSibling(-1, false);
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
    openSibling(-1, false);
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Right) ||
      mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    openSibling(1, false);
    return;
  }
}

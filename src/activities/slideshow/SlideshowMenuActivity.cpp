#include "SlideshowMenuActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <memory>
#include <string>
#include <utility>

#include "MappedInputManager.h"
#include "SlideshowArtSettingsActivity.h"
#include "SlideshowSettings.h"
#include "activities/home/FileBrowserActivity.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr int IDX_START = 0;
constexpr int IDX_FOLDER = 1;
constexpr int IDX_OPEN_FOLDER = 2;
constexpr int IDX_MODE = 3;
constexpr int IDX_INTERVAL = 4;
constexpr int IDX_START_MODE = 5;
constexpr int IDX_ORIENTATION = 6;
constexpr int IDX_ART = 7;

constexpr StrId menuNames[SlideshowMenuActivity::MENU_ITEMS] = {
    StrId::STR_START_PICTURE_SHOW,       StrId::STR_PICTURE_FOLDER,   StrId::STR_OPEN_PICTURE_FOLDER,
    StrId::STR_PICTURE_SHOW_MODE,        StrId::STR_INTERVAL,         StrId::STR_PICTURE_SHOW_START,
    StrId::STR_PICTURE_SHOW_ORIENTATION, StrId::STR_ART_MODE_SETTINGS};
// Labels of SlideshowSettings::StartMode.
constexpr StrId startModeNames[SlideshowSettings::START_MODE_COUNT] = {
    StrId::STR_START_FROM_BEGINNING, StrId::STR_START_RESUME, StrId::STR_START_RANDOM};
// Labels of SlideshowSettings::Orientation, the same as the reader's.
constexpr StrId orientationNames[SlideshowSettings::ORIENTATION_COUNT] = {StrId::STR_PORTRAIT, StrId::STR_LANDSCAPE_CW,
                                                                          StrId::STR_LANDSCAPE_CCW};
}  // namespace

SlideshowMenuActivity::SlideshowMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("SlideshowMenu", renderer, mappedInput) {
  for (int i = 0; i < MENU_ITEMS; i++) {
    rowItems_[i].label = I18N.get(menuNames[i]);
    rowItems_[i].actionValue = static_cast<int16_t>(i);
  }
}

const char* SlideshowMenuActivity::headerTitle() const { return tr(STR_PICTURE_SHOW); }

bool SlideshowMenuActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

void SlideshowMenuActivity::onBackButton() { onGoHome(); }

void SlideshowMenuActivity::pickFolder(const bool thenStart) {
  const std::string start = SLIDESHOW.folder.empty() ? std::string("/") : SLIDESHOW.folder;
  startActivityForResult(
      std::make_unique<FileBrowserActivity>(renderer, mappedInput, start, FileBrowserActivity::Mode::PickFolder),
      [this, thenStart](const ActivityResult& result) {
        if (result.isCancelled) {
          requestUpdate();
          return;
        }
        SLIDESHOW.folder = std::get<FilePathResult>(result.data).path;
        SLIDESHOW.saveToFile();
        if (thenStart && SLIDESHOW.hasFolder()) {
          activityManager.goToSlideshow();
          return;
        }
        requestUpdate();
      });
}

void SlideshowMenuActivity::activateIndex(const int index) {
  if (optionPopup.isActive()) return;
  app.clearTapFlash();
  switch (index) {
    case IDX_START:
      if (SLIDESHOW.hasFolder()) {
        activityManager.goToSlideshow();
      } else {
        pickFolder(/*thenStart=*/true);
      }
      return;
    case IDX_FOLDER:
      pickFolder(/*thenStart=*/false);
      return;
    case IDX_OPEN_FOLDER:
      if (!SLIDESHOW.folder.empty()) activityManager.goToFileBrowser(SLIDESHOW.folder);
      return;
    case IDX_MODE:
      SLIDESHOW.mode = SLIDESHOW.mode == SlideshowSettings::ART ? SlideshowSettings::PLAIN : SlideshowSettings::ART;
      SLIDESHOW.saveToFile();
      requestUpdate();
      return;
    case IDX_INTERVAL:
      optionPopup.show(tr(STR_INTERVAL), SlideshowSettings::INTERVAL_LABELS, SlideshowSettings::INTERVAL_COUNT,
                       SLIDESHOW.interval, [](const int selected) {
                         SLIDESHOW.interval = static_cast<uint8_t>(selected);
                         SLIDESHOW.saveToFile();
                       });
      requestUpdate();
      return;
    case IDX_START_MODE:
      SLIDESHOW.startMode = static_cast<uint8_t>((SLIDESHOW.startMode + 1) % SlideshowSettings::START_MODE_COUNT);
      SLIDESHOW.saveToFile();
      requestUpdate();
      return;
    case IDX_ORIENTATION:
      SLIDESHOW.orientation = static_cast<uint8_t>((SLIDESHOW.orientation + 1) % SlideshowSettings::ORIENTATION_COUNT);
      SLIDESHOW.saveToFile();
      requestUpdate();
      return;
    case IDX_ART:
      startActivityForResult(std::make_unique<SlideshowArtSettingsActivity>(renderer, mappedInput),
                             [this](const ActivityResult&) { requestUpdate(); });
      return;
    default:
      return;
  }
}

void SlideshowMenuActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  rowValues_[IDX_START].clear();
  rowValues_[IDX_FOLDER] = SLIDESHOW.folder.empty() ? tr(STR_NOT_SET) : SLIDESHOW.folder;
  rowValues_[IDX_OPEN_FOLDER].clear();
  rowValues_[IDX_MODE] = SLIDESHOW.mode == SlideshowSettings::ART ? tr(STR_ART_MODE) : tr(STR_SLIDESHOW);
  rowValues_[IDX_INTERVAL] = SlideshowSettings::INTERVAL_LABELS[SLIDESHOW.interval];
  rowValues_[IDX_START_MODE] = I18N.get(startModeNames[SLIDESHOW.startMode]);
  rowValues_[IDX_ORIENTATION] = I18N.get(orientationNames[SLIDESHOW.orientation]);
  rowValues_[IDX_ART].clear();
  for (int i = 0; i < MENU_ITEMS; i++) {
    rowItems_[i].value = rowValues_[i].empty() ? nullptr : rowValues_[i].c_str();
  }

  fui::ListProps props;
  props.items = rowItems_;
  props.count = static_cast<uint16_t>(MENU_ITEMS);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.valueInset = 8;
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}

void SlideshowMenuActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

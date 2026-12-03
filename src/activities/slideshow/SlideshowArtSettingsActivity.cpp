#include "SlideshowArtSettingsActivity.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "MappedInputManager.h"
#include "SlideshowSettings.h"
#include "activities/util/IntervalSelectionActivity.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr int IDX_STYLE = 0;
constexpr int IDX_BACKGROUND = 1;
constexpr int IDX_MIN_IMAGES = 2;
constexpr int IDX_MAX_IMAGES = 3;
constexpr int IDX_HEROES = 4;
constexpr int IDX_PIECES = 5;
constexpr int IDX_COVER = 6;
constexpr int IDX_BELOW = 7;
constexpr int IDX_PROTECT = 8;
constexpr int IDX_SHADOW = 9;
constexpr int IDX_ZOOM = 10;

constexpr StrId menuNames[SlideshowArtSettingsActivity::MENU_ITEMS] = {
    StrId::STR_STYLE,       StrId::STR_ART_BACKGROUND, StrId::STR_ART_MIN_IMAGES, StrId::STR_ART_MAX_IMAGES,
    StrId::STR_ART_HEROES,  StrId::STR_ART_PIECES,     StrId::STR_ART_COVER,      StrId::STR_ART_BELOW,
    StrId::STR_ART_PROTECT, StrId::STR_ART_SHADOW,     StrId::STR_ART_ZOOM};

constexpr StrId styleNames[SlideshowSettings::STYLE_COUNT] = {StrId::STR_ART_DITHER, StrId::STR_FILTER_CONTRAST,
                                                              StrId::STR_ART_AUTO};
constexpr const char* HERO_LABELS[SlideshowSettings::HERO_CHOICES] = {nullptr, "1", "2", "3", "4"};
constexpr const char* PROTECT_LABELS[SlideshowSettings::PROTECT_CHOICES] = {"0 %", "50 %", "75 %", "100 %"};
constexpr const char* ZOOM_LABELS[SlideshowSettings::ZOOM_CHOICES] = {"1x", "1.5x", "2x", "3x"};

int indexOf(const uint8_t* values, const int count, const int value) {
  const auto* found = std::find(values, values + count, value);
  return found == values + count ? 0 : static_cast<int>(found - values);
}

std::string percent(const int value) {
  char text[16];
  snprintf(text, sizeof(text), "%d %%", value);
  return text;
}

void save() {
  SLIDESHOW.sanitize();
  SLIDESHOW.saveToFile();
}
}  // namespace

SlideshowArtSettingsActivity::SlideshowArtSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("SlideshowArtSettings", renderer, mappedInput) {
  for (int i = 0; i < MENU_ITEMS; i++) {
    rowItems_[i].label = I18N.get(menuNames[i]);
    rowItems_[i].actionValue = static_cast<int16_t>(i);
  }
}

const char* SlideshowArtSettingsActivity::headerTitle() const { return tr(STR_ART_MODE_SETTINGS); }

bool SlideshowArtSettingsActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

void SlideshowArtSettingsActivity::pickNumber(const char* name, const StrId title, const int value, const int min,
                                              const int max, const int smallStep, const int largeStep,
                                              const StrId format, void (*apply)(int)) {
  startActivityForResult(std::make_unique<IntervalSelectionActivity>(renderer, mappedInput, name, title, value, min,
                                                                     max, smallStep, largeStep, format),
                         [this, apply](const ActivityResult& result) {
                           if (!result.isCancelled) {
                             apply(static_cast<int>(std::get<IntervalResult>(result.data).value));
                             save();
                           }
                           requestUpdate();
                         });
}

void SlideshowArtSettingsActivity::activateIndex(const int index) {
  if (optionPopup.isActive()) return;
  app.clearTapFlash();
  switch (index) {
    case IDX_STYLE:
      optionPopup.show(StrId::STR_STYLE, styleNames, SlideshowSettings::STYLE_COUNT, SLIDESHOW.style,
                       [](const int selected) {
                         SLIDESHOW.style = static_cast<uint8_t>(selected);
                         save();
                       });
      requestUpdate();
      return;
    case IDX_BACKGROUND:
      SLIDESHOW.blankPage = !SLIDESHOW.blankPage;
      save();
      requestUpdate();
      return;
    case IDX_MIN_IMAGES:
      pickNumber("ArtMinImages", StrId::STR_ART_MIN_IMAGES, SLIDESHOW.minImages, 1, 12, 1, 3, StrId::STR_NONE_OPT,
                 [](const int v) {
                   SLIDESHOW.minImages = static_cast<uint8_t>(v);
                   SLIDESHOW.maxImages = std::max(SLIDESHOW.maxImages, SLIDESHOW.minImages);
                 });
      return;
    case IDX_MAX_IMAGES:
      pickNumber("ArtMaxImages", StrId::STR_ART_MAX_IMAGES, SLIDESHOW.maxImages, SLIDESHOW.minImages, 12, 1, 3,
                 StrId::STR_NONE_OPT, [](const int v) { SLIDESHOW.maxImages = static_cast<uint8_t>(v); });
      return;
    case IDX_HEROES: {
      const char* labels[SlideshowSettings::HERO_CHOICES];
      for (int i = 0; i < SlideshowSettings::HERO_CHOICES; ++i)
        labels[i] = HERO_LABELS[i] ? HERO_LABELS[i] : tr(STR_ART_HEROES_RANDOM);
      optionPopup.show(tr(STR_ART_HEROES), labels, SlideshowSettings::HERO_CHOICES, SLIDESHOW.heroes,
                       [](const int selected) {
                         SLIDESHOW.heroes = static_cast<uint8_t>(selected);
                         save();
                       });
      requestUpdate();
      return;
    }
    case IDX_PIECES:
      pickNumber("ArtPieces", StrId::STR_ART_PIECES, SLIDESHOW.pieces, 4, 24, 1, 4, StrId::STR_NONE_OPT,
                 [](const int v) { SLIDESHOW.pieces = static_cast<uint8_t>(v); });
      return;
    case IDX_COVER:
      pickNumber("ArtCover", StrId::STR_ART_COVER, SLIDESHOW.coverPercent, 60, 100, 5, 10, StrId::STR_PERCENT_VALUE,
                 [](const int v) { SLIDESHOW.coverPercent = static_cast<uint8_t>(v); });
      return;
    case IDX_BELOW:
      pickNumber("ArtBelow", StrId::STR_ART_BELOW, SLIDESHOW.belowPercent, 0, 100, 10, 25, StrId::STR_PERCENT_VALUE,
                 [](const int v) { SLIDESHOW.belowPercent = static_cast<uint8_t>(v); });
      return;
    case IDX_PROTECT:
      optionPopup.show(
          tr(STR_ART_PROTECT), PROTECT_LABELS, SlideshowSettings::PROTECT_CHOICES,
          indexOf(SlideshowSettings::PROTECT_PERCENT, SlideshowSettings::PROTECT_CHOICES, SLIDESHOW.protectPercent),
          [](const int selected) {
            SLIDESHOW.protectPercent = SlideshowSettings::PROTECT_PERCENT[selected];
            save();
          });
      requestUpdate();
      return;
    case IDX_SHADOW:
      SLIDESHOW.shadow = !SLIDESHOW.shadow;
      save();
      requestUpdate();
      return;
    case IDX_ZOOM: {
      int current = 0;
      while (current < SlideshowSettings::ZOOM_CHOICES - 1 &&
             SlideshowSettings::ZOOM_PERCENT[current] != SLIDESHOW.maxZoomPercent) {
        ++current;
      }
      optionPopup.show(tr(STR_ART_ZOOM), ZOOM_LABELS, SlideshowSettings::ZOOM_CHOICES, current, [](const int selected) {
        SLIDESHOW.maxZoomPercent = SlideshowSettings::ZOOM_PERCENT[selected];
        save();
      });
      requestUpdate();
      return;
    }
    default:
      return;
  }
}

void SlideshowArtSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  rowValues_[IDX_STYLE] = I18N.get(styleNames[std::min<int>(SLIDESHOW.style, SlideshowSettings::STYLE_COUNT - 1)]);
  rowValues_[IDX_BACKGROUND] = SLIDESHOW.blankPage ? tr(STR_ART_BLANK) : tr(STR_ART_LAYER);
  rowValues_[IDX_MIN_IMAGES] = std::to_string(SLIDESHOW.minImages);
  rowValues_[IDX_MAX_IMAGES] = std::to_string(SLIDESHOW.maxImages);
  rowValues_[IDX_HEROES] = SLIDESHOW.heroes ? std::to_string(SLIDESHOW.heroes) : tr(STR_ART_HEROES_RANDOM);
  rowValues_[IDX_PIECES] = std::to_string(SLIDESHOW.pieces);
  rowValues_[IDX_COVER] = percent(SLIDESHOW.coverPercent);
  rowValues_[IDX_BELOW] = percent(SLIDESHOW.belowPercent);
  rowValues_[IDX_PROTECT] = percent(SLIDESHOW.protectPercent);
  rowValues_[IDX_SHADOW].clear();
  rowValues_[IDX_ZOOM] = ZOOM_LABELS[2];  // 2x, the default
  for (int i = 0; i < SlideshowSettings::ZOOM_CHOICES; ++i) {
    if (SlideshowSettings::ZOOM_PERCENT[i] == SLIDESHOW.maxZoomPercent) rowValues_[IDX_ZOOM] = ZOOM_LABELS[i];
  }
  for (int i = 0; i < MENU_ITEMS; i++) {
    rowItems_[i].value = rowValues_[i].empty() ? nullptr : rowValues_[i].c_str();
  }
  GUI.setCheckboxRow(rowItems_[IDX_SHADOW], SLIDESHOW.shadow);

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

void SlideshowArtSettingsActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

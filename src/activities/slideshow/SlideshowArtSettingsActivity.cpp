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
// Every option of every art type; the list shows the rows of the chosen type.
enum Row : uint8_t {
  IDX_ART_TYPE,
  IDX_STYLE,
  IDX_BACKGROUND,
  IDX_MIN_IMAGES,
  IDX_MAX_IMAGES,
  IDX_HEROES,
  IDX_PIECES,
  IDX_COVER,
  IDX_BELOW,
  IDX_PROTECT,
  IDX_SHADOW,
  IDX_ZOOM,
  IDX_PRINTS_MIN,
  IDX_PRINTS_MAX,
  IDX_TILT,
  IDX_PRINT_SHADOW,
  IDX_FASTENERS,
  ROW_COUNT
};

constexpr StrId menuNames[ROW_COUNT] = {StrId::STR_ART_TYPE,       StrId::STR_STYLE,          StrId::STR_ART_BACKGROUND,
                                        StrId::STR_ART_MIN_IMAGES, StrId::STR_ART_MAX_IMAGES, StrId::STR_ART_HEROES,
                                        StrId::STR_ART_PIECES,     StrId::STR_ART_COVER,      StrId::STR_ART_BELOW,
                                        StrId::STR_ART_PROTECT,    StrId::STR_ART_SHADOW,     StrId::STR_ART_ZOOM,
                                        StrId::STR_ART_MIN_PRINTS, StrId::STR_ART_MAX_PRINTS, StrId::STR_ART_TILT,
                                        StrId::STR_ART_SHADOW,     StrId::STR_ART_FASTENERS};

constexpr Row COLLAGE_ROWS[] = {IDX_ART_TYPE, IDX_STYLE, IDX_BACKGROUND, IDX_MIN_IMAGES, IDX_MAX_IMAGES, IDX_HEROES,
                                IDX_PIECES,   IDX_COVER, IDX_BELOW,      IDX_PROTECT,    IDX_SHADOW,     IDX_ZOOM};
constexpr Row POLAROID_ROWS[] = {IDX_ART_TYPE,   IDX_STYLE, IDX_BACKGROUND,   IDX_PRINTS_MIN,
                                 IDX_PRINTS_MAX, IDX_TILT,  IDX_PRINT_SHADOW, IDX_FASTENERS};
static_assert(sizeof(COLLAGE_ROWS) <= SlideshowArtSettingsActivity::MENU_ITEMS, "rows fit the list");
static_assert(sizeof(POLAROID_ROWS) <= SlideshowArtSettingsActivity::MENU_ITEMS, "rows fit the list");

// The rows of the chosen art type.
const Row* rows(int& count) {
  if (SLIDESHOW.artType == SlideshowSettings::POLAROID) {
    count = static_cast<int>(sizeof(POLAROID_ROWS));
    return POLAROID_ROWS;
  }
  count = static_cast<int>(sizeof(COLLAGE_ROWS));
  return COLLAGE_ROWS;
}

std::string degreeLabel(const int value) {
  char text[16];
  snprintf(text, sizeof(text), "%d\u00b0", value);
  return text;
}

constexpr StrId styleNames[SlideshowSettings::STYLE_COUNT] = {StrId::STR_ART_DITHER, StrId::STR_FILTER_CONTRAST,
                                                              StrId::STR_ART_AUTO};
constexpr StrId backgroundNames[SlideshowSettings::BACKGROUND_COUNT] = {StrId::STR_ART_LAYER, StrId::STR_ART_WHITE,
                                                                        StrId::STR_ART_BLACK};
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
  for (int i = 0; i < MENU_ITEMS; i++) rowItems_[i].actionValue = static_cast<int16_t>(i);
}

int SlideshowArtSettingsActivity::listCount() const {
  int count = 0;
  rows(count);
  return count;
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
  int count = 0;
  const Row* shown = rows(count);
  if (index < 0 || index >= count) return;
  switch (shown[index]) {
    case IDX_ART_TYPE:
      SLIDESHOW.artType = static_cast<uint8_t>((SLIDESHOW.artType + 1) % SlideshowSettings::ART_TYPE_COUNT);
      save();
      requestUpdate();
      return;
    case IDX_STYLE:
      optionPopup.show(StrId::STR_STYLE, styleNames, SlideshowSettings::STYLE_COUNT, SLIDESHOW.artStyle(),
                       [](const int selected) {
                         SLIDESHOW.artStyle() = static_cast<uint8_t>(selected);
                         save();
                       });
      requestUpdate();
      return;
    case IDX_PRINTS_MIN:
      pickNumber("ArtMinPrints", StrId::STR_ART_MIN_PRINTS, SLIDESHOW.polaroidMin, 2, 12, 1, 3, StrId::STR_NONE_OPT,
                 [](const int v) {
                   SLIDESHOW.polaroidMin = static_cast<uint8_t>(v);
                   SLIDESHOW.polaroidMax = std::max(SLIDESHOW.polaroidMax, SLIDESHOW.polaroidMin);
                 });
      return;
    case IDX_PRINTS_MAX:
      pickNumber("ArtMaxPrints", StrId::STR_ART_MAX_PRINTS, SLIDESHOW.polaroidMax, SLIDESHOW.polaroidMin, 12, 1, 3,
                 StrId::STR_NONE_OPT, [](const int v) { SLIDESHOW.polaroidMax = static_cast<uint8_t>(v); });
      return;
    case IDX_TILT:
      pickNumber("ArtTilt", StrId::STR_ART_TILT, SLIDESHOW.polaroidTilt, 0, 15, 1, 5, StrId::STR_DEGREES_VALUE,
                 [](const int v) { SLIDESHOW.polaroidTilt = static_cast<uint8_t>(v); });
      return;
    case IDX_PRINT_SHADOW:
      SLIDESHOW.polaroidShadow = !SLIDESHOW.polaroidShadow;
      save();
      requestUpdate();
      return;
    case IDX_FASTENERS:
      SLIDESHOW.polaroidFasteners = !SLIDESHOW.polaroidFasteners;
      save();
      requestUpdate();
      return;
    case IDX_BACKGROUND:
      optionPopup.show(StrId::STR_ART_BACKGROUND, backgroundNames, SlideshowSettings::BACKGROUND_COUNT,
                       SLIDESHOW.artBackground(), [](const int selected) {
                         SLIDESHOW.artBackground() = static_cast<uint8_t>(selected);
                         save();
                       });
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

  int count = 0;
  const Row* shown = rows(count);
  for (int i = 0; i < count; i++) {
    std::string& value = rowValues_[i];
    value.clear();
    switch (shown[i]) {
      case IDX_ART_TYPE:
        value = SLIDESHOW.artType == SlideshowSettings::POLAROID ? tr(STR_ART_POLAROID) : tr(STR_ART_COLLAGE);
        break;
      case IDX_STYLE:
        value = I18N.get(styleNames[std::min<int>(SLIDESHOW.artStyle(), SlideshowSettings::STYLE_COUNT - 1)]);
        break;
      case IDX_BACKGROUND:
        value = I18N.get(
            backgroundNames[std::min<int>(SLIDESHOW.artBackground(), SlideshowSettings::BACKGROUND_COUNT - 1)]);
        break;
      case IDX_MIN_IMAGES:
        value = std::to_string(SLIDESHOW.minImages);
        break;
      case IDX_MAX_IMAGES:
        value = std::to_string(SLIDESHOW.maxImages);
        break;
      case IDX_HEROES:
        value = SLIDESHOW.heroes ? std::to_string(SLIDESHOW.heroes) : tr(STR_ART_HEROES_RANDOM);
        break;
      case IDX_PIECES:
        value = std::to_string(SLIDESHOW.pieces);
        break;
      case IDX_COVER:
        value = percent(SLIDESHOW.coverPercent);
        break;
      case IDX_BELOW:
        value = percent(SLIDESHOW.belowPercent);
        break;
      case IDX_PROTECT:
        value = percent(SLIDESHOW.protectPercent);
        break;
      case IDX_ZOOM:
        value = ZOOM_LABELS[2];  // 2x, the default
        for (int z = 0; z < SlideshowSettings::ZOOM_CHOICES; ++z) {
          if (SlideshowSettings::ZOOM_PERCENT[z] == SLIDESHOW.maxZoomPercent) value = ZOOM_LABELS[z];
        }
        break;
      case IDX_PRINTS_MIN:
        value = std::to_string(SLIDESHOW.polaroidMin);
        break;
      case IDX_PRINTS_MAX:
        value = std::to_string(SLIDESHOW.polaroidMax);
        break;
      case IDX_TILT:
        value = degreeLabel(SLIDESHOW.polaroidTilt);
        break;
      default:  // checkbox rows
        break;
    }
    rowItems_[i] = {};
    rowItems_[i].label = I18N.get(menuNames[shown[i]]);
    rowItems_[i].actionValue = static_cast<int16_t>(i);
    rowItems_[i].value = value.empty() ? nullptr : value.c_str();
    if (shown[i] == IDX_SHADOW) GUI.setCheckboxRow(rowItems_[i], SLIDESHOW.shadow);
    if (shown[i] == IDX_PRINT_SHADOW) GUI.setCheckboxRow(rowItems_[i], SLIDESHOW.polaroidShadow);
    if (shown[i] == IDX_FASTENERS) GUI.setCheckboxRow(rowItems_[i], SLIDESHOW.polaroidFasteners);
  }

  fui::ListProps props;
  props.items = rowItems_;
  props.count = static_cast<uint16_t>(count);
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

#pragma once

#include <I18n.h>

#include <string>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

// Art-mode submenu of the Picture show: style, background and the collage parameters, kept in SLIDESHOW.
class SlideshowArtSettingsActivity final : public UiListActivity {
 public:
  explicit SlideshowArtSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  static constexpr int MENU_ITEMS = 11;

  void render(RenderLock&&) override;

 private:
  OptionPopup optionPopup;

  int listCount() const override { return MENU_ITEMS; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  const char* headerTitle() const override;

  // Number picker for one setting; `apply` stores the chosen value.
  void pickNumber(const char* name, StrId title, int value, int min, int max, int smallStep, int largeStep,
                  StrId format, void (*apply)(int));

  std::string rowValues_[MENU_ITEMS];
  freeink::ui::ListItem rowItems_[MENU_ITEMS]{};
};

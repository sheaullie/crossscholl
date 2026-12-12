#pragma once

#include <I18n.h>

#include <string>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

// Art-mode submenu of the Picture show: the art type first, then only the options of that type (each type keeps
// its own), all kept in SLIDESHOW.
class SlideshowArtSettingsActivity final : public UiListActivity {
 public:
  explicit SlideshowArtSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  // The most rows any art type shows (Collage: the art type and 11 options).
  static constexpr int MENU_ITEMS = 12;

  void render(RenderLock&&) override;

 private:
  OptionPopup optionPopup;

  int listCount() const override;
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

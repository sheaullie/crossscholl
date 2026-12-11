#pragma once

#include <string>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

// Picture show menu, opened from Home and with Back from a running show: start, picture folder, mode,
// interval and the art-mode settings. Everything is kept in SLIDESHOW.
class SlideshowMenuActivity final : public UiListActivity {
 public:
  explicit SlideshowMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  static constexpr int MENU_ITEMS = 8;

  void render(RenderLock&&) override;

 private:
  OptionPopup optionPopup;

  int listCount() const override { return MENU_ITEMS; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  void onBackButton() override;
  const char* headerTitle() const override;

  // Picks the picture folder, then starts the show when `thenStart` is set.
  void pickFolder(bool thenStart);

  std::string rowValues_[MENU_ITEMS];
  freeink::ui::ListItem rowItems_[MENU_ITEMS]{};
};

# 003 Screenshot combo and saving collages

Status: Implemented · Since: 2026-12 (baseline, written after the fact) · Code: `src/main.cpp` (combo),
`src/activities/util/BmpViewerActivity.cpp` (`getScreenshotInfo`, `onScreenshotSaved`),
`src/activities/boot_sleep/SleepActivity.cpp` (last collage as sleep screen)

## Goal
Take a screenshot reliably with Power + a side button, and keep a collage one likes as a picture file, also as the
sleep screen.

## Behaviour
- **B1** Pressing Power and either side button (up or down) at the same time, in any order, saves a screenshot to
  `/screenshots/`.
- **B2** Nothing else happens until all buttons are released: no page turn, no sleep, no power-button action.
- **B3** In art mode, the combo saves the collage on screen to `/collages/` instead, and the show does not move on.
  - The file is named `collage-YYYYMMDD-HHMMSS.bmp` when the clock is set.
  - Otherwise it is named `collage-NNNN.bmp`, using the first free number.
- **B4** The latest saved collage can be the sleep screen (sleep screen "Last saved collage", persisted as `LAST_COLLAGE = 9`).
- **B5** With the art-mode menu open, the combo saves a normal screenshot of the menu. Closing the menu then starts
  a new collage, because the stored copy of the collage was used for the screenshot flash.

## Decisions
- Both side buttons count, because a specific one was hard to hit together with Power.
- The combo stays active until all buttons are up. Earlier, releasing in the wrong order was read as a page turn
  or as sleep.

## Out of scope
- Screenshots on devices without side buttons (CrossPoint's own handling).
- Choosing the file name.

## Technical constraints
- The combo must be checked before the power button's sleep and click handling in `main.cpp`.
- The screenshot flash reuses the stored-frame slot that art mode uses for the collage under the menu.

## Device test checklist
- [ ] While reading: Power + Side up saves to `/screenshots/`, with no page turn and no sleep (B1, B2)
- [ ] The same with Side down, and pressing the side button first (B1)
- [ ] Art mode: the combo saves to `/collages/`, and the collage stays (B3)
- [ ] Sleep screen "Last saved collage": the saved collage appears on sleep (B4)
- [ ] Art-mode menu open: the combo saves the menu screenshot; closing starts a new collage (B5)

## Open questions
- None.

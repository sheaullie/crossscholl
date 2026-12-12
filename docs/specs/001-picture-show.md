# 001 Picture show

Status: Implemented · Since: 2026-12 (baseline, written after the fact) · Code:
`src/activities/util/BmpViewerActivity.*`, `src/activities/util/CollagePlanner.*`, `src/SlideshowSettings.*`,
`src/activities/home/` (Picture show menu), `src/main.cpp` (resume, power saving, battery guard),
`src/components/SleepMoon.*`, `lib/hal/HalPowerManager.*`

## Goal
Turn the reader into a picture frame: show the pictures of a folder one after another, or build ever new collages
of torn paper snippets from them ("art mode"), for hours or days, unattended and on battery.

## Behaviour

### Menu and start
- **B1** "Picture show" on the list Home screen always opens the Picture show menu first. Its first row, already
  selected, starts the show.
- **B2** The menu offers:
  - Start picture show
  - Picture folder (the last one is preselected, chosen with "Use this folder")
  - Open picture folder (in Browse Files)
  - Mode: Slideshow / Art mode
  - Interval: 10 s, 30 s, 1 min, 5 min, 30 min, 1 h, 6 h, 12 h, 24 h
  - Start: From the start / Resume / Random (B5, B19)
  - Orientation (B17)
  - Art mode settings (B12)
- **B3** All settings persist in `/.crosspoint/slideshow.json`. Out-of-range values are clamped on load.
- **B4** **Back** during a show returns to the menu.

### Slideshow
- **B5** Where a slideshow starts depends on the Start setting:
  - **From the start:** always at the first picture (file names sorted).
  - **Resume** (default): at the last picture shown when it is still in the folder, else at the first. The
    position is saved when the show is left (Back, switching off, menu), not at every change.
  - **Random:** at a random picture, then in random order (B19).
  - Waking a show that was switched off always continues at the picture it showed (B8), whatever the setting.
  - Art mode ignores the setting: collages pick their pictures at random anyway.
- **B6** The show loops: after the last picture comes the first, both automatically and when paging by hand
  (buttons, side keys, Bluetooth page turner, swipe). A single picture opened from Browse Files does not loop by
  hand.

### Switching off and on
- **B7** Switching off during a show keeps the picture on screen with the Quick Resume moon in the bottom corner.
  Grayscale pictures keep their gray levels: they are redrawn with the moon in every gray pass.
- **B8** Switching on continues the show where it stopped. The moon disappears on wake. Holding **Back** while
  switching on goes to Home instead.

### Power
- **B9** From an interval of 5 min, the show saves power 30 s after the last button press:
  - Bluetooth turns off, and the device sleeps between changes, which still happen on time.
  - Any button wakes it; that press does nothing else and turns Bluetooth back on.
  - No power saving while USB power is connected.
- **B10** Deep-discharge guard: on battery, a running show checks the battery every 60 s. At 10 % or less it
  switches the device off with the picture on screen and a note at the bottom. Switching on after charging
  continues the show.

### Art mode
- **B11** A collage is built piece by piece from 4 to 9 random BMP pictures of the folder (setting), until about
  90 % of the screen is covered. The interval is the pause between collages; paging starts the next one.
- **B12** Art mode settings start with **Art**: Collage (B11–B16) or Polaroid wall (spec 004). Below it the page
  shows only the options of the chosen art; each art keeps its own. The Collage options:
  - Style: Dither / Contrast / Auto
  - Background: over the last collage / white page / black page
  - Pictures per collage: min. and max.
  - Hero pieces: random 2–3, or 1–4
  - Number of pieces
  - Coverage
  - Share of pieces below the heroes
  - Keeping hero centres free: 0 / 50 / 75 / 100 %
  - Shadow
  - Maximum zoom: 100 / 150 / 200 / 300 %
- **B13** Layout: 2–3 large "hero" pieces near the golden-section points. Many small and few large other pieces,
  spread by a noise field and pushed apart. About half lie below the heroes, the rest on top, and pieces on top
  keep off a hero's centre when it is protected.
- **B14** Source regions:
  - Each piece weighs 4 candidate windows. Down: centred on the upper thirds line, the middle and the lower
    thirds line, plus one anywhere. Across: mostly the middle, else a thirds line or anywhere.
  - The candidate with the most detail wins, balancing brightness with its neighbours.
  - Parts of a picture already on screen are avoided.
- **B15** Scale:
  - In about 70 % of collages exactly one hero shows nearly its whole picture (85–100 %), shaped like the
    picture (aspect 0.6–1.6).
  - All other pieces show parts from 0.7× to the maximum zoom, relative to the picture scaled to fill the screen.
- **B16** Style Auto:
  - Contrast where a piece splits cleanly into dark and light (split explains ≥ 72 % of the variance and the
    spread is ≥ 28), else dither.
  - About one piece in five rolls the style at random instead; contrast then needs a spread of at least 12.

### Orientation
- **B17** Orientation: Portrait, Landscape CW or Landscape CCW (the reader's labels), so the frame can stand
  either way. The running show is drawn upright for it; the Picture show menu and the in-show popup menu stay
  portrait like all other menus. Every picture and every collage piece stands upright for the viewer whatever the
  shape of its source picture; a picture of the other shape is shown whole with white margins. Collages use the
  whole landscape area. Asleep, the picture, the moon and the low-battery note stay in the show's orientation, and
  the show resumes rotated. A single picture opened from Browse Files stays portrait.
- **B18** Sleep screen "Last saved collage": a collage wider than high (saved from a landscape show) is shown in
  landscape, filling the screen (the show's landscape direction, else Landscape CW).

### Random order
- **B19** With Start = Random, a slideshow shows every picture of the folder once in a shuffled order, then
  shuffles again. The first picture of a new round is never the one just shown, so no picture appears twice in a
  row. The automatic change and paging forward follow the order; paging back goes back in it, and from the first
  picture of a round to its last. After waking, the order is shuffled anew, starting with the picture shown.

## Decisions
- The menu always opens first (B1); a direct start was confusing.
- Collage variety is intentional: not every collage is a hit, and the hope for an even better one is part of the
  appeal. Tuning favours surprise over predictability (B14–B16).
- Hard thirds-only or centre-only rules were tried and dropped: centre-only showed dull middles, thirds-only missed
  centred subjects.
- Power saving starts at 5 min, because shorter intervals gain little from sleeping.
- A picture whose shape does not match the show's orientation is shown upright with margins, neither cropped nor
  turned sideways (B17).
- Orientation is the renderer's per-pixel rotation (`GfxRenderer::setOrientation`): source pictures and
  snippets need no rotation of their own.

## Out of scope
- JPG/PNG pictures in art mode (BMP only).
- Reader images (EPUB) keep the standard Quick Resume behaviour.
- The low-battery note is drawn in black and white over grayscale pictures.

## Technical constraints
- **X4 light sleep:** GPIO13 latches the battery MOSFET. It must be held (`gpio_hold_en`) during light sleep, or
  the device loses power (`HalPowerManager::lightSleep`).
- **Grayscale BMPs** are drawn in three passes (BW, LSB, MSB). A later BW-only refresh darkens them, so anything
  drawn over a kept grayscale frame has to go into every pass (B7).
- `RenderLock` is not recursive; `onExit` already runs under it.
- Art mode reads uncompressed BMPs up to 2048 px wide straight from the SD card; 480×800 8-bit grayscale is
  fastest. The ESP32-C3 has no FPU, so the planner uses fixed point for source regions.

## Device test checklist
- [ ] Home → Picture show: the menu appears, the first row is selected (B1)
- [ ] Change folder, mode and interval, reboot: the values are kept (B3)
- [ ] Slideshow, page past the last picture: the first appears, and back again (B6)
- [ ] Slideshow with a grayscale BMP, switch off: the picture is as bright as before, with the moon (B7)
- [ ] Switch on: the moon is gone and the show continues; with Back held, Home appears (B8)
- [ ] Art mode, switch off and on: the collage shows the moon, which is gone after waking (B7, B8)
- [ ] Interval 5 min on battery: after 30 s the device sleeps, a change happens on time, a button wakes it (B9)
- [ ] The same on USB: no power saving (B9)
- [ ] Battery ≤ 10 % on battery: the device switches off with the note (B10)
- [ ] Art mode, several collages: heroes, varied pieces, no repeated parts, sometimes one near-whole picture
  (B13–B15)
- [ ] Style Auto: mostly sensible choice, now and then a surprising one, no near-solid black pieces (B16)
- [ ] Both landscape orientations, portrait and landscape source pictures, slideshow and art mode: everything
  upright, collages fill the landscape screen, paging works (B17)
- [ ] Landscape show, switch off: moon upright in the bottom-left corner of the rotated picture, gray levels kept;
  switch on: resumes rotated, moon gone (B17)
- [ ] Back to the menu: portrait; a single picture from Browse Files: portrait (B17)
- [ ] Start = From the start: the show always begins with picture 1, also after Back and a new start (B5)
- [ ] Start = Resume: leave at picture 4, start again: it continues at picture 4 (B5)
- [ ] Start = Random: the first picture varies; one round shows every picture once; the next round has another
  order and no picture twice in a row; paging back shows the previous picture of the order (B19)
- [ ] Every Start setting: switch off and on, the show continues at the same picture (B5, B8)
- [ ] Landscape art mode, save a collage, sleep screen "Last saved collage": fills the screen in landscape (B18)

## Open questions
- None.

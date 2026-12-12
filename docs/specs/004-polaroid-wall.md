# 004 Polaroid wall

Status: Implemented · Since: 2026-12 · Code: `src/activities/util/BmpViewerActivity.*`,
`src/activities/util/PolaroidPlanner.*` (new), `src/SlideshowSettings.*`,
`src/activities/slideshow/SlideshowArtSettingsActivity.*`

## Goal
A second kind of art mode: the pictures of the folder pinned to a wall as tilted, overlapping Polaroid
prints. It is calmer than the torn-paper collage and shows each photo whole and recognisable.

## Behaviour

### Choosing it
- **B1** Art mode has an **Art** setting: **Collage** (the existing torn-paper collage, spec 001 B11–B16) or
  **Polaroid wall**. The Picture show menu's mode stays Slideshow / Art mode.
- **B2** The art mode settings page shows the **Art** row first and below it only the options of the chosen art.
  Each art keeps its own options, so switching back and forth changes nothing in the other's settings.

### The wall
- **B3** **Background** (own setting for the Polaroid wall): Layer over (default) paints each wall over the previous
  one, the first one on a white page; White and Black start every wall on an empty page of that colour. The collage
  has the same three choices (spec 001 B12).
- **B3a** A wall shows a random number of Polaroids between **min.** and **max.** (settings, default 4–7,
  range 2–12). Each Polaroid shows a different random BMP picture of the folder while the folder has enough.
- **B4** A Polaroid is white paper with a thin dark outline. Its photo area is square, with narrow borders on three
  sides and a wide border below, in the proportions of a classic instant print.
- **B5** The photo fills the square with a square part of the picture. In about a third of the Polaroids it shows
  the whole shorter side; otherwise it zooms in at random, up to 1.7 times, but never so far that the photo turns
  blocky. Of four candidate windows, three lie near the thirds and middle lines (spec 001 B14), shifted at
  random, and the fourth anywhere. Usually the one with the most detail wins, sometimes the runner-up,
  so the same picture shows different parts on different walls.
- **B6** Each Polaroid is tilted by a random angle up to **max. tilt** (setting 0–15°, default 8°) to either side.
- **B7** All Polaroids of a wall have the same size, chosen so that the wall looks full but each photo stays
  recognisable: fewer Polaroids are larger. They lie in loose rows or columns that fill the screen, with as even
  numbers as possible. Each row or column slides along itself at random, and each Polaroid moves at random within
  the free room of its cell and a little beyond, so neighbours may overlap and the grid does not show. Polaroids may
  reach past the screen edges, but about two thirds of each one stay on screen. Of up to eight random layouts, the
  first that covers about 70 % of the screen without burying a Polaroid is used, otherwise the best one. They are
  drawn in random order, so any of them may lie on top of its neighbours.
- **B8** **Shadow** (setting, default on): each Polaroid casts a short shadow down and to the right, as collage
  snippets do.
- **B9** **Tape and pins** (setting, default on): most Polaroids are fixed at the top edge, with either a strip of
  translucent tape or a pin, chosen at random. Some have neither.
- **B10** **Style** (own setting for the Polaroid wall): Dither, Contrast or Auto, applied to each photo as in the
  collage (spec 001 B16, including the occasional random roll in Auto).
- **B11** The wall is assembled one Polaroid at a time on screen. When it is complete, a clean refresh removes the
  ghosting.

### Everything else as in art mode
- **B12** Interval and paging start the next wall. Orientation (spec 001 B17), sleep with the moon, resume after
  switching on, power saving, the low-battery guard, and saving with Power + a side button (spec 003) all work as for
  collages. A saved wall goes to `/collages/` like a collage.

## Decisions
- It is an art type inside art mode, not a third picture show mode, because it shares art mode's BMP pipeline,
  settings page and in-show menu. "Collage" becomes the name of the existing art type.
- The photo area is square (classic look). Showing the whole picture with margins would need differently shaped
  prints, and the square crop keeps the wall regular.
- By default a wall paints over the last one, so earlier prints peek out from under the new ones, as on a real pin
  board; the outline keeps each new Polaroid's edge visible. A pin wall texture was not wanted.
- Polaroids may be cut off by the screen edge: keeping them all whole made the walls look too regular.
- All Polaroids of a wall have one size: mixed sizes weakened the look of a set of instant prints.
- No captions: there is no handwriting font, and file names rarely make good captions.

## Out of scope
- JPG and PNG pictures (BMP only, as in art mode).
- Captions and dates.
- Grayscale photos (all styles are 1-bit, as in the collage).

## Technical constraints
- **Rotation:** the photo region is sampled once into a 4-bit gray buffer at its on-screen size, at most about
  32 KB, allocated per Polaroid and freed after it. It is then drawn tilted with inverse mapping, one screen pixel
  at a time, and dithered or thresholded in screen space so the dither pattern stays upright. When the buffer cannot
  be allocated, that Polaroid is skipped and logged.
- Rotation uses fixed point (the ESP32-C3 has no FPU), with sine and cosine computed once per Polaroid.
- The frame, outline, shadow, tape and pin are drawn with the same inverse mapping, so their edges tilt with the
  print.
- Planning is pure logic with a fixed footprint, like `CollagePlanner`, so it can be tested on the host.

## Device test checklist
- [ ] Art mode settings: the Art row switches between Collage and Polaroid wall, and the rows below change with it.
  Values set for one art are kept when switching back (B1, B2)
- [ ] Background: Layer over, White and Black work for the wall and for the collage, on the settings page and in the
  in-show menu, each art keeping its own (B2, B3)
- [ ] Polaroid wall: 4–7 tilted Polaroids of one size in an irregular arrangement, some cut off by the screen edge, different photos, square crops that vary from wall to wall, wide bottom border (B3–B7)
- [ ] Min./max. and max. tilt change the wall; tilt 0° gives straight prints (B3, B6)
- [ ] Shadow off and tape/pins off remove them (B8, B9)
- [ ] Each style works; Auto mixes contrast and dither (B10)
- [ ] Piece-by-piece build, then a clean refresh (B11)
- [ ] Landscape, sleep and wake with the moon, saving to `/collages/`, interval and paging (B12)
- [ ] Collage still works unchanged

## Open questions
- None.

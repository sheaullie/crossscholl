# 002 Power double click "Previous book"

Status: Implemented · Since: 2026-12 (baseline, written after the fact) · Code: `src/main.cpp` (handler),
`src/CrossPointSettings.h` (`PWR_PREVIOUS_BOOK`), `src/SettingsList.h`, `src/MappedInputManager.cpp`,
`src/HomeButtonInput.h`, `src/HomeButtonSettings.h`, `docs/controls.md`

## Goal
Switch between the two books one is reading with a double click on the power button, each at its saved position.

## Behaviour
- **B1** The option **Previous book** appears under Settings → Controls → Power button → Double click.
- **B2** While reading, a double click opens the most recently read *other* book, the first entry of the recent
  books that is not the open book and still exists, at its saved position.
- **B3** Repeated double clicks switch back and forth between the two latest books, because opening a book moves it
  to the front of the recent list.
- **B4** On Home, a double click opens the last book.
- **B5** Elsewhere (menus, settings, picture show) the double click does nothing.
- **B6** It is not offered where the power button is also Confirm.
- **B7** With a double-click action set, a single click waits up to half a second before its own action runs
  (existing CrossPoint behaviour).

## Decisions
- The previous book comes from the recent-books list, so no new state is stored.
- A missing file is skipped, and the next recent book is taken.

## Out of scope
- Cycling through more than two books.
- Other buttons.

## Technical constraints
- The double click is detected by `PowerButtonClickInput` and mapped through `SETTINGS.doublePwrBtn`.
- The value `PWR_PREVIOUS_BOOK = 11` is persisted in the settings. Upstream must not reuse 11 for another action;
  check this on every upstream merge.

## Device test checklist
- [ ] The setting shows "Previous book" (German "Vorheriges Buch") (B1)
- [ ] Read book A, then book B; a double click opens A at its position, another opens B (B2, B3)
- [ ] A double click on Home opens the last book (B4)
- [ ] A double click in Settings does nothing (B5)
- [ ] Delete book A from the card; a double click in B opens the next older book or nothing (Decisions)

## Open questions
- None.

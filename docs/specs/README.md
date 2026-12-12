# Feature specs

Lightweight specs for the features this fork adds on top of CrossPoint. A spec says **what** a feature does and
**why**, in terms a user can check on the device. The code says how.

The fork's code is AI-generated (see the [README](../../README.md#ai-generated-code)). The specs are where the
maintainer decides the behaviour, and their device test checklists are how it is checked before a merge.

## Why specs here

- **Upstream merges:** when a CrossPoint change touches the same code, the spec tells what must still hold after
  the merge, and its test checklist is the regression test.
- **Decisions stay visible:** settled questions ("the menu always opens first") are written down once instead of
  being re-discussed.
- **Smaller changes:** a new request first updates the spec (behaviour and checklist), then the code.

## Workflow

1. **New feature or change:** write or update the spec first: goal, behaviour, open questions. Agree on it.
2. **Build:** implement against the spec. When the code has to deviate, update the spec in the same branch.
3. **Test:** run the device checklist. Record the result in the PR.
4. **Upstream merge:** run the checklists of the specs whose code the merge touched.

Specs are numbered in order of creation (`NNN-short-name.md`) and never renumbered. A feature that is removed keeps
its spec with status **Retired**.

## Template

```markdown
# NNN Title

Status: Draft | Accepted | Implemented | Retired · Since: YYYY-MM-DD · Code: main files

## Goal
One or two sentences: what the user gets and why.

## Behaviour
- **B1** Observable rule, phrased so it can be checked on the device.
- **B2** ...

## Decisions
- Choice made, and why (alternatives that were dropped).

## Out of scope
- What this feature deliberately does not do.

## Technical constraints
- Hardware or code facts the implementation must respect.

## Device test checklist
- [ ] Step → expected result (refers to B-numbers)

## Open questions
- ...
```

## Specs

| No. | Feature | Status |
|---|---|---|
| [001](001-picture-show.md) | Picture show: slideshow and art-mode collages | Implemented |
| [002](002-previous-book.md) | Power double click "Previous book" | Implemented |
| [003](003-screenshot-and-collage-saving.md) | Screenshot combo and saving collages | Implemented |
| [004](004-polaroid-wall.md) | Polaroid wall (art mode) | Implemented |

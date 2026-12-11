# crossscholl fork rules

This repository is **crossscholl**, a personal fork of CrossPoint Reader. Read [AGENTS.md](AGENTS.md) and its
linked guidance first. These fork rules come after it and **take precedence where they differ**. `AGENTS.md` and
`.agents/` stay as in CrossPoint, so upstream merges stay simple.

## Purpose and scope

- The fork adds a picture show (slideshow, art-mode collages), "Previous book" on a power double click and a
  robust screenshot combo. They lie outside CrossPoint's `SCOPE.md` on purpose.
- Keep everything else close to CrossPoint. Do not change upstream code unless a fork feature needs it, and keep
  such changes small to limit merge conflicts.
- The fork is tested on the Xteink X4 only.

## Spec first

- Fork features are specified in [docs/specs/](docs/specs/README.md). For a new feature or a change, update or
  write the spec first (behaviour, decisions, device test checklist), agree it with the maintainer, then write
  the code. Update the spec in the same branch when the code has to deviate.
- Before a PR the maintainer runs the device test checklist of the affected specs on hardware.

## What the agent may do

These rules replace the matching parts of `AGENTS.md` "Human ownership" and `.agents/rules/git-workflow.md`:

- **Commit** on a feature branch after a clean build and the maintainer's successful device test, when the
  maintainer approves.
- **Push and open PRs** only on the maintainer's explicit instruction. PRs target `origin/develop` (this fork),
  never CrossPoint.
- **PR descriptions** may be written by the agent. They state what was tested on hardware and what was not.
- **Reviews:** the four reviews of `firmware-handoff` are optional; the maintainer decides per change. A build
  without warnings and the maintainer's device test remain required.
- Branch names and commit message format follow `.agents/rules/git-workflow.md`.

## AI transparency

All code and documentation the fork adds is AI-generated (see the README section "AI-generated code").

- Every commit the agent creates ends with a co-author trailer, for example
  `Co-Authored-By: Claude <noreply@anthropic.com>` with the model name. This overrides the rule "No assistant
  co-author or generated-by trailers" for this fork.
- PR descriptions end with a short note that the change was generated with Claude Code, and answer the PR
  template's "AI Usage" question with YES.
- Never present AI-generated work as written by a person.

## Upstream sync

1. On a branch `chore/upstream-sync`, merge `upstream/develop` into `develop`.
2. Resolve conflicts so that fork features and upstream changes both stay; run `git submodule update --init
   freeink-sdk` after the merge.
3. Build without warnings, then have the maintainer run the checklists of the specs whose code the merge touched.
4. Open the PR on the maintainer's instruction and delete the branch after the merge.

## Language

Repository-facing text (code comments, docs, specs, commit messages, PRs) is in plain English. Conversation
with the maintainer may be in German.

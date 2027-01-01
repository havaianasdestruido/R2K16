# Web Studio — final goal (recorded 2027-01-01, do not start yet)

Status: **recorded goal only.** This document exists so the direction is not
lost. It does not start any web work, and nothing in it overrides the order
in `PHASES.md`.

## Order of work

1. **First: finish the offline Studio.** The current todo/phases come first —
   Studio building and running offline on Windows, macOS and Linux, on top of
   the shared core, as already recorded in `PHASES.md` ("Studio is the heart
   of the project").
2. **Only after that: the web version.** Once the offline Studio work is
   finished, the next goal is a web version of Studio (and the web player
   alongside it).

No web work starts before step 1 is done: no WebAssembly build setup, no
Qt 6 migration for the web, no web-specific code, dependencies or stubs added
in the meantime. If a change would only serve the web goal, it waits.

## The web goal

- **Studio on the web**, built with **Qt 6 / WebAssembly**, with a **native
  toolbar**.
- **Player on the web** as well, sharing the same core.
- **Import and export in both.** The web player and the web Studio must both
  be able to:
  - import and export **files** (local files, picked from / saved to the
    user's machine through the browser);
  - import and export **maps** (places);
  - import and export **models**.

  Import/export is not a Studio-only feature and not a player-only feature:
  it applies to files, maps and models, in the player and in Studio alike.

## Non-goals

- **Mobile is not a goal.** The web version targets desktop browsers; making
  it work on phones/tablets does not drive any decision here.
- **Starting now is not a goal.** This is the final goal after the offline
  Studio, not a parallel track.

## Open questions (for when the web phase actually starts)

- What "native toolbar" means in the browser context (browser-native chrome
  around the canvas vs. a Qt toolbar rendered natively), and which Studio
  actions live there.
- Which exact file/map/model formats import and export must support first,
  and how large files are handled within browser memory limits.
- How the Qt 6 move is sequenced against the desktop builds so Windows,
  macOS and Linux keep working as before (per the rules in `PHASES.md`:
  small, earned dependency bumps; no major jump that forces readapting the
  whole codebase).

## Acceptance sketch (future, not current work)

The web goal is met when, after the offline Studio is finished: Studio runs
in a desktop browser via Qt 6/WebAssembly with its native toolbar, the player
runs in the browser too, and both can import and export files, maps and
models through the browser — with the offline Windows/macOS/Linux builds
unregressed.

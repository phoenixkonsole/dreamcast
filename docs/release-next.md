# After 1.92 (draft of the notes, number still open)

Collected as the changes arrive in `main`; becomes `docs/release-<number>.md`.

- **New: Aliens versus Predator.** The Marine and the Alien demo for the PC on one disc. The creator downloads them. The source code is
  (c) 1999-2000 Rebellion, for non-commercial use only. Films, music and multiplayer are missing, the full version is not supported.
- **Nintendo 64 emulator:** 0.5 to 18 % less computing time, depending on the game: a whole sound program runs as code of the
  Dreamcast, and large fixed pages of memory are read directly. Changes of scene and loading find changed code again faster. The sky
  was missing in games with a certain graphics program for landscapes. Not all games reach full speed.
- **Crazy Taxi 3:** converter and program for the PC demo are in the repository, not yet in the creator.
- Building the packages: 25 instead of 10 minutes for the tests, a slow Windows runner had stopped the package.

All tested in the emulator Flycast only, not on a real console.

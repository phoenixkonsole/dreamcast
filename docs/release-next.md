# After 1.92 (draft of the notes, number still open)

Collected as the changes arrive in `main`; becomes `docs/release-<number>.md`.

- **Doom 3, full version:** the creator stopped with "Couldn't load default.cfg", probably for everybody with it. Its `game00.pk4`
  holds a mark for program files, and in our single archive that mark hid the whole game. Reproduced with the demo and such a mark, and corrected; not yet confirmed with the real full version. The version without
  the patch 1.3.1 is refused with a clear message, because the game would stop at the start.
- **Doom 3:** the title names the testers Carlos David Cuello and Retro Gaming Systems.
- **New: Aliens versus Predator.** The Marine and the Alien demo for the PC on one disc. The creator downloads them. The source code is
  (c) 1999-2000 Rebellion, for non-commercial use only. Films, music and multiplayer are missing, the full version is not supported.
- **Nintendo 64 emulator:** 0.5 to 18 % less computing time, depending on the game: a whole sound program runs as code of the
  Dreamcast, and large fixed pages of memory are read directly. Changes of scene and loading find changed code again faster. The sky
  was missing in games with a certain graphics program for landscapes. Not all games reach full speed.
- **New: Crazy Taxi 3.** The way through the PC demo of 2004 with its own data: customers and groups, traffic, dash and drift, sound and
  music. The creator downloads the demo after showing its licence, which is strict: it forbids passing the demo on and adapting it.
  Everybody decides for themselves whether the law of their country allows the conversion of their own copy.
- **Sonic Heroes:** a converter for the files of the PC version is in the repository. It is no playable port and not in the creator.
- Building the packages: 25 instead of 10 minutes for the tests, a slow Windows runner had stopped the package.

All tested in the emulator Flycast only, not on a real console.

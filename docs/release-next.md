# After 1.92 (draft of the notes, number still open)

Collected as the changes arrive in `main`; becomes `docs/release-<number>.md`.

- **Doom 3, full version:** the creator stopped with "Couldn't load default.cfg", probably for everybody with it. Its `game00.pk4`
  holds a mark for program files, and in our single archive that mark hid the whole game. Reproduced with the demo and such a mark, and corrected; not yet confirmed with the real full version. The version without
  the patch 1.3.1 is refused with a clear message, because the game would stop at the start.
- **Doom 3:** the title names the testers Carlos David Cuello and Retro Gaming Systems.
- **New: Aliens versus Predator.** The Marine and the Alien demo for the PC on one disc. The creator downloads them. The source code is
  (c) 1999-2000 Rebellion, for non-commercial use only. Films, music and multiplayer are missing, the full version is not supported.
- **Nintendo 64 emulator:** the sound programs of seven more games run as code of the Dreamcast. Three games show 22 instead of 5, 33
  instead of 12 and 25 instead of 8 pictures a second at their start. Many games need a little less computing time, and changes of
  scene and loading are faster. Corrected: the sky was missing in some games; in others there was a frame at the edge of the picture,
  hidden parts shone through and lines were missing. Not all games reach full speed.
- **New: Crazy Taxi 3.** The way through the PC demo of 2004 with its own data: customers and groups, traffic, dash and drift, sound and
  music. The driving follows measurements of the running demo; 50 to 60 pictures a second in the emulator. The creator downloads the demo after showing its licence, which is strict: it forbids passing the demo on and adapting it.
  Everybody decides for themselves whether the law of their country allows the conversion of their own copy.
- **Sonic Heroes:** a converter for the files of the PC version is in the repository. It is no playable port and not in the creator.
- Building the packages: 25 instead of 10 minutes for the tests, a slow Windows runner had stopped the package.

All tested in the emulator Flycast only, not on a real console.

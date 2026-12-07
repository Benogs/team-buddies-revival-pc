Team Buddies - native PC port, Benogs Edition {VERSION}
========================================================

A native 64-bit Windows port of Team Buddies (PlayStation, 2000), European release (SCES-01923),
with mouse and keyboard controls like a PC game and an adjustable camera height.
Bring your own disc: this package contains no game data.

START
  1. Unzip this package into a folder you can write to (not Program Files).
  2. Run TeamBuddiesLauncher.exe.
  3. Choose the .cue (or the .bin) of your European disc image (SCES-01923) and press Play.
     The game asks for the language (English, French, German, ...) after the logo.
  Install, beside Choose disc, puts the disc into this folder (disc\) once: after that your own
  .cue and .bin aren't needed any more.
  Needs Windows 10/11 64-bit and a Direct3D 11 graphics card.
  The programs aren't code-signed, so Windows may show "Windows protected your PC":
  choose More info, then Run anyway.

FILES
  TeamBuddiesLauncher.exe   settings, disc choice, patch notes and Play
  TeamBuddies.exe           the game (also runs on its own)
  SDL3.dll                  controllers
  PLAYING.md                settings, controls, hotkeys, online play
  CHANGELOG.md              what changed in each version
  LICENSE, licenses\        the licences of this port and of the code it uses

  The game writes teambuddies.ini (settings), teambuddies.log, savedata\ (saves) and screenshots\
  into this folder, Install the disc\ folder. To update, unzip a new version over this one: settings,
  saves and the installed disc are kept.
  If the game crashes or stalls, the reason is in teambuddies.log; attach it to a bug report.

LEGAL
  This is a fan project. It is not made, endorsed or supported by the game's developer or
  publishers, or anyone who holds rights to the game. It contains no game data: no disc image, no
  files from the disc, no graphics, sound, music or movies. TeamBuddies.exe holds the game's
  program translated to native code only; at every start it reads the game's data from your disc
  image. You need your own copy of the European disc. The project sells nothing.

  This port is free software under the GNU General Public License, version 3 or later (LICENSE).
  Benogs Edition: a modified version of Team Buddies Revival PC
  (https://github.com/LostTheCodeInside/team-buddies-revival-pc), changed by Benogs in December 2026:
  support for the European disc, mouse and keyboard controls, camera height, and the launcher's look.
  Source code: {SOURCE}
  SDL3: zlib licence (licenses\SDL3.txt). xBR-lv2 by Hyllian: MIT licence (licenses\xBR-lv2.txt).
  Team Buddies and its data, names and trademarks belong to their owners.

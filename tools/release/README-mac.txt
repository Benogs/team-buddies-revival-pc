Team Buddies - native PC port {VERSION} for macOS
=================================================

A native 64-bit macOS port of Team Buddies (PlayStation, 2000), USA release (SLUS-00869).
Bring your own disc: this package contains no game data.
Needs a Mac with Apple Silicon (M1 or later) and macOS 26 or newer.

EXPERIMENTAL: this Mac version is new. The game plays, but it has had little testing. Online play with
a Windows PC works (tested both direct and through the server's relay); with a Linux PC it has not been
tested yet. If something goes wrong, please report it with teambuddies.log.

START
  1. Unpack this package into a folder you can write to:
       tar xzf TeamBuddies-{VERSION}-macos-arm64.tar.gz
  2. macOS blocks programs it has not checked. This one is signed only locally (not notarized), so once, in
     Terminal, in that folder:
       xattr -dr com.apple.quarantine .
  3. Run ./TeamBuddiesLauncher from Terminal in that folder: choose your USA disc image (SLUS-00869, the
     .cue), change settings, read the patch notes and press Play. It also checks for updates and installs them.
  4. Or run ./TeamBuddies directly. It finds the .cue next to it, or asks for it, and remembers the path;
     ./TeamBuddies "path/to/game.cue" also works. Settings: teambuddies.ini in the same folder (written at
     the first start) and the hotkeys (PLAYING.md).
  Needs a Mac with Apple silicon (M1 or later). Built and tested only on macOS 27.2; the binary's minimum
  version is 27.2 (SDL3 26.0), so older macOS versions are not supported by this build. The hardware renderer
  draws with Vulkan through MoltenVK (included); the original 1x software renderer is the fallback.
  Keys: F11 is taken by macOS (Show Desktop), so toggle fullscreen with Option+Return. On a MacBook keyboard
  hold Fn for the F-key hotkeys (F9 = online play) unless "Use F1, F2, etc. keys as standard function keys" is on.

FILES
  TeamBuddiesLauncher disc, settings, patch notes, updates
  TeamBuddies         the game
  libSDL3.0.dylib     window, sound, controllers and Vulkan (SDL 3)
  libMoltenVK.dylib   Vulkan on top of Metal (MoltenVK)
  PLAYING.md          settings, controls, hotkeys, online play
  CHANGELOG.md        what changed in each version
  LICENSE, licenses/  the licences of this port and of the code it uses

  The game writes teambuddies.ini (settings), teambuddies.log, savedata/ (saves) and screenshots/ into this
  folder. The launcher updates itself and the game (signed downloads from GitHub). To update by hand,
  unpack a new version over this one: settings and saves are kept.
  If the game crashes or stalls, the reason is in teambuddies.log; attach it to a bug report.

LEGAL
  This is a fan project. It is not made, endorsed or supported by the game's developer or
  publishers, or anyone who holds rights to the game. It contains no game data: no disc image, no
  files from the disc, no graphics, sound, music or movies. TeamBuddies holds the game's program
  translated to native code only; at every start it reads the game's data from your disc image.
  You need your own copy of the USA disc. The project sells nothing.

  This port is free software under the GNU General Public License, version 3 or later (LICENSE).
  Source code: {SOURCE}
  SDL3: zlib licence (licenses/SDL3.txt). MoltenVK: Apache 2.0 licence (licenses/MoltenVK.txt).
  xBR-lv2 by Hyllian: MIT licence (licenses/xBR-lv2.txt).
  Launcher fonts: Roboto (SIL Open Font License, licenses/Roboto-OFL.txt) and Material Symbols
  (Apache License 2.0, licenses/MaterialSymbols-Apache-2.0.txt), drawn with stb_truetype by Sean Barrett
  (MIT licence or public domain, licenses/stb.txt).
  Team Buddies and its data, names and trademarks belong to their owners.

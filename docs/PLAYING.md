# Players' guide

## Starting

Run `TeamBuddiesLauncher.exe` (Linux and macOS: `./TeamBuddiesLauncher`) to change settings, choose the disc image
and play; it hides while the game runs. The disc image is a `.cue` with its `.bin`, or a `.bin` alone. **Install**,
beside Choose disc, puts it into the game folder once (`disc\Team Buddies.cue` and its tracks): after that your own
files aren't needed any more. On the same drive it is a second name for the same file (a hard link: no extra space),
on another drive a copy. `TeamBuddies.exe` (`./TeamBuddies`) also runs on its own: it takes the installed disc, else
the `.cue` next to it (or in parent folders), or asks for it, then remembers the path in `teambuddies.ini`. The USA
(SLUS-00869) and European (SCES-01923) discs are supported; each needs the game built for it (see
[BUILDING.md](BUILDING.md)). The European version runs at 50 Hz like the PAL original and asks for the language
after the logo.

The Linux and macOS versions are experimental. On Linux without Vulkan drivers the game falls back to the software
renderer. On macOS run `xattr -dr com.apple.quarantine .` once in Terminal in the game's folder after unpacking
(the build isn't notarized).

Everything the game writes stays in its folder: `teambuddies.ini`, `teambuddies.log`, `savedata\`,
`screenshots\`, `aicache\`. The launcher offers new versions; you can also unpack one over the old one by hand.
Settings and saves are kept.

Battle Select's Death Match list ends with Four Fords and The Great Flood, two maps the game builds when it starts
from the disc's own art (2-4 players offline, up to 6 online). If they can't be built, the list has the game's own
maps only. The European disc gets them too, with their names and loading pictures.

Battle Select's BATTLE LIMIT is a time of your choosing, 1 to 99 minutes: left or right changes it by a minute, held
it runs on (and stops at 1 and at 99). The row shows the time, 12:00 say, where the game had SHORT, MEDIUM and LONG
(5, 10 and 15 minutes), and the battle's clock starts there, offline and online alike. The battle types with score
limits still have them, after the times: left from 1:00, or right from 99:00. The game itself keeps only its own three
times, so after a restart the row starts at 5, 10 or 15 minutes again.

## Saves

One file per save in `savedata\SLUS-00869\` (card 2: `savedata\SLUS-00869\card2\`; the European disc:
`savedata\SCES-01923\`), named after the save's
PlayStation file name and holding its raw 8 KB blocks. The game sees an ordinary memory card built from those
files; the previous version of a save it overwrites or deletes goes to `backup\`. Old `memcards\cardN.mcd`
images are split into files on the first start and kept as `cardN.mcd.migrated`.

## Settings (`teambuddies.ini`)

The launcher's Settings page writes these; the file can also be edited by hand.

| Key | Values |
|---|---|
| `renderer` | `hardware` (upscaled: Direct3D 11 on Windows, Vulkan on Linux and macOS) or `software` (original 1x) |
| `resolution_scale` | 1–8 (internal resolution multiplier; above the window's size it is averaged down, like supersampling), or `screen`: the smallest that fills the picture on your screen (in a window, the window's, as it resizes) |
| `anti_aliasing` | `off`, `fxaa`, `msaa2x`/`4x`/`8x` (polygon edges), `ssaa2x`/`4x`/`8x` (edges and textures) (hardware renderer, F1) |
| `display` | `window`, `borderless`, `fullscreen` (exclusive) |
| `window_width`, `window_height` | window size for `display = window` |
| `fullscreen_resolution` | `desktop` or `WIDTHxHEIGHT` (e.g. `1920x1080`): the screen's mode for `display = fullscreen`, at the desktop's refresh rate when the monitor has it at that size; a size the monitor lacks keeps the desktop's |
| `vsync` | `true` / `false` (always on under macOS) |
| `show_fps` | `true` / `false`: an FPS counter in the top-left corner (Shift+F10), one small line like `VULKAN 144FPS 6.94MS RAM 718MB`: what draws the picture (`DX11`, `VULKAN` or `SOFTWARE`), the frames shown per second (in-between frames included), the time one frame takes and the game's memory; `GPU` (its time for a frame) and `VRAM` where the system reports them |
| `show_ping` | `true` / `false`: online, the other players' ping in the top-right corner (see Online play) |
| `frame_rate` | `original` (gameplay runs at 30), a rate such as `60`, `120`, `144`, `240` (up to 500), or `monitor` (its refresh rate): in-between frames are drawn, the game keeps its speed; with `vsync` at most the monitor's rate (hardware renderer, F10) |
| `aspect` | `4:3`, `16:9`, `wide` (the window's shape), `stretch`, `pixels` (whole-number scaling) |
| `widescreen_hack` | widens the 3D view (to 16:9, or to the window's shape with `aspect = wide`); use it with `aspect = 16:9` or `wide`: with `stretch` in a 4:3 window the 3D looks squeezed |
| `texture_filtering` | `off` (original texels), `bilinear` (small sprites such as text stay sharp), `xbr` (pixel art redrawn with smooth edges; heavy above 4x resolution) (F7) |
| `ai_disk_cache_mb` | MB of disk for the pictures `texture_filtering = ai` has redrawn, kept in `aicache\` so they show at once next time (default `-1` = no limit, it only stops when the disk has under 1 GB free; a number = at most that many MB; `0` = off). Deleting the folder is safe; the launcher's Graphics tab shows its size and empties it (Clear) |
| `ai_disk_cache_clear` | `true`: the game empties `aicache\` once when it starts, then sets this back to `false` |
| `hd_text` | the game's letters and HUD numbers redrawn from smooth high-resolution reconstructions (default `true`; hardware renderer) |
| `true_color` | render without the PS1's 15-bit dithering |
| `smooth_output` | bilinear filtering of the final image |
| `cpu_cycles_per_instruction` | 2.0 = original speed, lower = faster CPU (less slowdown) |
| `multitap` | emulate a multitap on port 1 (4 players) |
| `volume` | 0–200 (percent): 100 is the original loudness; above it is louder, with the loudest peaks rounded off instead of crackling |
| `vibration` | controller rumble |
| `analog_stick` | `true` / `false`: the controller works as a DualShock in analog mode, so the left stick walks in any direction (default `true`); `false`: 8 directions, the stick works like the d-pad. Online the host's setting counts for every player |
| `mouse` | `true` / `false`: in a battle the mouse turns the camera freely and your buddy faces where it looks (see Controls; default `true`) |
| `mouse_sensitivity` | 1–1000 (percent): how far the camera turns as the mouse moves (default 100) |
| `camera_stick` | `true` / `false`: a controller's right stick turns the camera in a battle, pushed up the buddy faces where it looks (default `true`) |
| `camera_angle` | 15–85 (degrees): how steeply the battle camera looks down; 45 is the original. The arrow keys up and down change it in a battle, and it is kept (default 45) |
| `camera_tilt` | `fixed`: the camera stays at `camera_angle`; `free`: moving the mouse (or the right stick) up and down tilts it too (default `fixed`) |
| `camera_invert_y` | `true` / `false`: with `camera_tilt = free`, moving the mouse up tilts the camera down (default `false`) |
| `mouse_<button>` | what each mouse button presses in a battle (`left`, `right`, `middle`, `back`, `forward`, `wheel_up`, `wheel_down`): a PlayStation button by its `key_` name (`square`, `r1`, `triangle`, ...) or `none` |
| `skip_intro` | tap Start through the logos, intro movies and title at boot |
| `fast_loading` | `true` / `false`: loading screens run as fast as the PC allows, online too (default `true`) |
| `check_updates` | `true` / `false`: the launcher asks GitHub for a newer release when it opens; "Update now" installs a signed one and keeps settings and saves |
| `discord_presence` | `true` / `false`: Discord shows that you're playing and where (menus, story map, battle, a movie); needs the Discord app running on the same PC |
| `button_icons` | `auto` (prompts follow the device used last), `playstation`, `xbox`, `keyboard` |
| `key_<button>`, `pad_<button>` | what presses each PlayStation button (`up`, `down`, `left`, `right`, `cross`, `circle`, `square`, `triangle`, `l1`, `r1`, `l2`, `r2`, `start`, `select`, `l3`, `r3`) and `fast_forward`; `key_camera_up`, `key_camera_down`, `key_camera_left`, `key_camera_right` (keyboard only) set the battle camera's height and turn it: `key_` takes up to two keys, comma-separated (`Z`, `Space`, `Page Down`, `Num 5`, `Left Shift`, ...; `none` = no key), `pad_` one controller button (`south`, `east`, `west`, `north`, `back`, `start`, `left_shoulder`, `right_trigger`, `dpad_up`, ...; `none`). A value the game doesn't know keeps the default. The launcher's Buttons tab (Settings) sets all but `fast_forward` |
| `online_address`, `online_port` | last host joined and UDP port (ONLINE menu, F9 dialog) |
| `match_server` | matchmaking server (`host[:port]`, default port 7847) for Quick Match and room codes; default: the project's public server; empty = direct play only |
| `log_level` | 0 = errors only, 1 = warnings (default), 2 = live status log + console window |

## Controls

Keyboard and mouse (player 1), by default:

| | Keys | Mouse | PlayStation |
|---|---|---|---|
| Walk | W A S D | | D-pad |
| Turn the camera, aim | ← → | move | right stick |
| Camera higher / lower | ↑ ↓ | | |
| Fire | Left Ctrl or C | left button | □ |
| Lock onto a target | Left Shift | right button | R1 |
| Binoculars | V | middle button | R2 |
| Jump | Space or Z | | ✕ |
| Action (pick up, enter, ...) | E or X | | ○ |
| Switch buddy | Q | wheel | △ |
| Orders | F | back side button | L1 |
| Build instructions | R | forward side button | L2 |
| Start / Select | Enter or P / Backspace or Right Shift | | Start / Select |
| Pause / back | Esc | | Start / △ |
| Fast-forward (hold) | Tab | | |

In the menus the mouse works like in a PC game: point at a box, row or word and it is selected, click it to pick
it. Click the little arrows beside a setting to change it (volume, battle type, map, colour), and click the button
lines at the bottom left (*SELECT*, *BACK*, *CONTINUE*, *START*) to press them. On the language screen at the
start the arrows change the language. The pause menu in a battle works the same way, all its pages too (camera,
map, options, exit); on its sound page click or drag along a volume bar to set that volume. Where there is nothing to
point at (the results) a click is ✕. The right or back side button goes back (△), the wheel moves up and down; the
arrows move as the D-pad. Esc goes back in the menus and pauses a battle offline (Esc again carries on, and on a page
of the pause menu goes back from it); online, where nobody can pause, it lets go of the mouse. The intros (the logos,
the intro movie) skip with either mouse button or Esc, as with Start.

In a battle the mouse turns the camera freely, not only in the game's 45 degree steps (Select still does those),
and your buddy faces where the camera looks: W walks ahead, S backs off, A and D step sideways while you keep aiming.
The game takes the mouse when a battle starts and hides the cursor; pausing (or Esc online) lets go of it, a click
into the window takes it again (that click fires nothing). The camera's height stays where you set it: the launcher's
Camera height slider or ↑ ↓ in a battle (15 to 85 degrees, 45 is the original); ← → turn it. With
`camera_tilt = free` (launcher: Free camera tilt) moving the mouse up and down tilts it as well. Locking a target (R1) leaves the facing to the game. `mouse = false` turns
this off, `mouse_sensitivity` sets the speed and `mouse_*` the buttons. A controller's right stick turns the camera
the same way (`camera_stick`); pushed up, the buddy faces where the camera looks. Online the turns and heights
travel with the other inputs, so every player can use the mouse and pick their own camera height.

An ini from the version before kept the arrows for walking next to WASD: they become the camera keys.

A `teambuddies.ini` from an older version whose keys were all still the old defaults (arrows, Z/X/A/S, Q/W/E/R)
gets the new layout; one with keys you changed keeps them. Every PlayStation button, on the keyboard
and on controllers, can be moved in the launcher (Settings, Buttons: click a key slot and press the new key;
the Mouse page there picks what each mouse button does;
Reset tab restores the defaults) or with `key_*` / `pad_*` in `teambuddies.ini`, fast-forward only there
(`key_fast_forward`, `pad_fast_forward`); button prompts show the keys you chose.
Controllers (Xbox, DualShock 4, DualSense, Switch Pro and other SDL-supported pads,
hot-pluggable) are players 1–4; the first shares player 1 with the keyboard. Button prompts in menus switch
between PlayStation, Xbox and keyboard glyphs to match the device you last used.

Hotkeys: F1 anti-aliasing, F2/F3 internal resolution, F4 widescreen hack, F5 smooth output, F6 aspect ratio,
F7 texture filtering, F8 true color, F9 online play, F10 frame rate (original / the configured rate),
Shift+F10 FPS counter, F11 or Alt+Enter fullscreen, F12 screenshot (`screenshots\`), hold Tab (or the key set for fast-forward) to fast-forward.
Online, Shift+F1 to F4 are quick chat (below).

## Online play (2-6 players)

Online play is still experimental: if a match stops with a connection problem or "the games diverged", please
report it with every player's `teambuddies.log`. Everyone needs the same version of the game and the same disc
image; an older version cannot join a newer one, and the European and USA versions cannot play together. Online the
European version plays in English.

### Getting into a game

On the main menu pick *ONLINE* (right of *MULTI*), then:

- *QUICK MATCH*: puts you in a game with other players looking for one (up to 6) and picks the host.
- *ROOM LIST*: the open public rooms, the fullest first. Pick one to join it.
- *CREATE ROOM*: makes your own room and asks which kind. *PUBLIC*: anyone can join, from the room list or
  Quick Match. *PRIVATE*: only those you give the room code can join. Either way the waiting room shows a
  5-letter room code you can send to your friends.
- *JOIN GAME*: type the room code (or the host's address). Keyboard: Enter connects, Esc goes back.
  Controller: up/down change the last character, right adds one, left deletes.

No port forwarding is needed for room codes and Quick Match: players find each other through the matchmaking
server (`match_server`, by default the project's public one; you can run your own `server/tbmatch`). The game
connects players straight to each other where it can, and passes the moves on for those who can't. If the server
can't be reached, a *PRIVATE* room opens without a code and says why; friends then join with your address.

F9 opens the same choice as a window (on Linux the address is asked by `zenity` or `kdialog`). Command line:
`--quick [port]`, `--room [port]`, `--listed [port]`, `--code <CODE>`, `--host [port]`, `--join <address>[:port]`,
`--server <host[:port]>` (overrides `match_server`), `--delay N` (input delay, up to 15 frames).

### Waiting room

Everyone waits in the waiting room on the main menu. It shows the room code, each player's ping and who is
ready, and the progress while the host's memory cards are sent. The host is player 1; the others become players
2-6 in the order they join. When everyone is ready the host presses the start button shown on screen; the
screen says *STARTING* for a moment while every PC gets ready. The leave button shown on screen leaves the
waiting room.

Quick chat: L1 says GG, R1 WAIT, L2 GO and R2 THANKS in the waiting room, Battle Select and Team Select;
Shift+F1 to F4 say the same at any time, battles included. Everyone sees it at the top of the screen for a few
seconds.

### Picking the battle

- *Battle Select* opens by itself. Player 1 picks the battle type, map, limit (any time from 1 to 99 minutes) and
  toys while the others watch, then presses *NEXT*. Every map, battle type, toy and option is open online, whatever your story progress (your
  save is not changed).
- *Team Select*: everyone picks a colour (left/right) and presses *READY*. There are no strength stars: every team
  plays at full strength. When everyone is ready, player 1 presses *START*; *BACK* returns to Battle Select.
- Triangle in Battle Select or Team Select opens the party menu: *LEAVE* takes you back to the online menu while
  the others play on; for player 1 it is *DISBAND*, which ends the party for everyone.
- The host's analog stick setting counts for everyone.
- After each Death Match the top of the screen says who won (the last team left) and every player's wins so
  far. Other battle types are not counted. The score starts again with a new session or when a player leaves.

### What's different online

- Every battle starts with the teams' bases shuffled.
- With 3 or more players the multitap is turned on for everyone.
- With 5 or 6 players every battle type can be played (Capture with two neutral teams instead of four). Players
  5 and 6 have their own colours, every map gets two more bases with a house and flag, and every team can have
  up to four buddies. Six Death Match maps (Quarrelsome Quarry to Temple Tantrum) get a reshaped version, and
  Battle Hill gets four more bases around the middle.
- Battle Hill with 3 or more players has its bases further apart than the original, which was made for 2.
  With 2 players it is the original map.
- Four Fords and The Great Flood can be played by 2 to 6 players.
- Each PC shows only its own player, full screen. The radar map shows the bases and your own buddies, but not
  the other players' buddies; it is round, and with 3 or more players it sits in the top left corner and turns
  red while your base is under attack.

### Connections

- All PCs run the whole game in lockstep and send only the pad input, so play feels like local multiplayer with
  a small input delay picked from the slowest connection. A check every 2 seconds spots desyncs.
- In a room made through the matchmaking server (room code, room list, Quick Match) the server keeps the
  clock and collects everyone's input. When one player's connection is late the others do not stop: that
  player's buddies repeat their last move for up to a quarter of a second, then stand still until its
  input arrives again. The ping lines then show every player's ping to the server, your own too, all marked
  `S`, and a line turns orange while the server has nothing from that player. A PC that cannot draw every
  frame in time skips pictures to keep up, so only its own picture gets less smooth. A game joined by
  address works as described above: everyone waits for everyone.
- While you play, the top-right corner shows your ping to every other player, like `P2  34 MS`, about once a
  second. One slow connection slows everyone, so this shows whose it is. `H` after it: that player reaches you
  through the host; `S`: through the matchmaking server. A line turns orange when the game just had to wait for
  that player. `--`: not known (yet, or that player has an older version). `show_ping = false` hides it.
- When the game waits over a second for a player, the screen says who it is waiting for.
- If a player leaves or drops, a short message at the top says so ("Player 3 left", "Player 3 disconnected") and
  the others play on; that player's buddies stand still.
- In a room code or Quick Match game, two players who lose the link to each other both stay: the host passes
  their moves on. In a game joined by address, one of them leaves.
- If the host leaves in the middle of a battle, you keep your team and camera until that battle is over; then
  the game continues offline. The same happens when only one player is left.
- Port: UDP 7845 (`online_port`). The game asks your router to open it (UPnP and other common methods) and
  closes it again when you leave. Only for games joined by address must the host's port be reachable: if the
  router won't open it, forward it by hand and allow the game through the firewall.

## Problems

If the game crashes or stalls, the reason and a stack trace are written to `teambuddies.log`; attach it (and
`teambuddies.ini`) to a bug report.

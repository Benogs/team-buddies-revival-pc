# Players' guide

## Starting

Run `TeamBuddiesLauncher.exe` (Linux and macOS: `./TeamBuddiesLauncher`) to change settings, choose the disc image
and play; it hides while the game runs. `TeamBuddies.exe` (`./TeamBuddies`) also runs on its own: it finds
the `.cue` next to it (or in parent folders) or asks for it, then remembers the path in `teambuddies.ini`. Only the USA disc (SLUS-00869) is supported.

The Linux and macOS versions are experimental. On Linux without Vulkan drivers the game falls back to the software
renderer. On macOS run `xattr -dr com.apple.quarantine .` once in Terminal in the game's folder after unpacking
(the build isn't notarized).

Everything the game writes stays in its folder: `teambuddies.ini`, `teambuddies.log`, `savedata\`,
`screenshots\`, `aicache\`. The launcher offers new versions; you can also unpack one over the old one by hand.
Settings and saves are kept.

Battle Select's Death Match list ends with Four Fords and The Great Flood, two maps the game builds when it starts
from the disc's own art (2-4 players offline, up to 6 online). If they can't be built, the list has the game's own
maps only.

## Saves

One file per save in `savedata\SLUS-00869\` (card 2: `savedata\SLUS-00869\card2\`), named after the save's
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
| `show_fps` | `true` / `false`: an FPS counter in the top-left corner (Shift+F10): FPS = frames shown per second (in-between frames included), GAME = the game's own new frames per second (30 in battle, 60 in menus, lower when it slows down) |
| `frame_rate` | `original` (gameplay runs at 30), a rate such as `60`, `120`, `144`, `240` (up to 500), or `monitor` (its refresh rate): in-between frames are drawn, the game keeps its speed; with `vsync` at most the monitor's rate (hardware renderer, F10) |
| `aspect` | `4:3`, `16:9`, `wide` (the window's shape), `stretch`, `pixels` (whole-number scaling) |
| `widescreen_hack` | widens the 3D view (to 16:9, or to the window's shape with `aspect = wide`); use it with `aspect = 16:9` or `wide`: with `stretch` in a 4:3 window the 3D looks squeezed |
| `texture_filtering` | `off` (original texels), `bilinear` (small sprites such as text stay sharp), `xbr` (pixel art redrawn with smooth edges; heavy above 4x resolution) (F7) |
| `ai_disk_cache_mb` | MB of disk for the pictures `texture_filtering = ai` has redrawn, kept in `aicache\` so they show at once next time (default `256`, up to `4096`; `0` = off). Deleting the folder is safe; the launcher's Graphics tab shows its size and empties it (Clear) |
| `ai_disk_cache_clear` | `true`: the game empties `aicache\` once when it starts, then sets this back to `false` |
| `hd_text` | the game's letters and HUD numbers redrawn from smooth high-resolution reconstructions (default `true`; hardware renderer) |
| `true_color` | render without the PS1's 15-bit dithering |
| `smooth_output` | bilinear filtering of the final image |
| `cpu_cycles_per_instruction` | 2.0 = original speed, lower = faster CPU (less slowdown) |
| `multitap` | emulate a multitap on port 1 (4 players) |
| `volume` | 0–200 (percent): 100 is the original loudness; above it is louder, with the loudest peaks rounded off instead of crackling |
| `vibration` | controller rumble |
| `analog_stick` | `true` / `false`: the controller works as a DualShock in analog mode, so the left stick walks in any direction (default `true`); `false`: 8 directions, the stick works like the d-pad. Online the host's setting counts for every player |
| `skip_intro` | tap Start through the logos, intro movies and title at boot |
| `fast_loading` | `true` / `false`: loading screens run as fast as the PC allows, online too (default `true`) |
| `check_updates` | `true` / `false`: the launcher asks GitHub for a newer release when it opens; "Update now" installs a signed one and keeps settings and saves |
| `discord_presence` | `true` / `false`: Discord shows that you're playing and where (menus, story map, battle, a movie); needs the Discord app running on the same PC |
| `button_icons` | `auto` (prompts follow the device used last), `playstation`, `xbox`, `keyboard` |
| `key_<button>`, `pad_<button>` | what presses each PlayStation button (`up`, `down`, `left`, `right`, `cross`, `circle`, `square`, `triangle`, `l1`, `r1`, `l2`, `r2`, `start`, `select`, `l3`, `r3`) and `fast_forward`: `key_` takes up to two keys, comma-separated (`Z`, `Space`, `Page Down`, `Num 5`, `Left Shift`, ...; `none` = no key), `pad_` one controller button (`south`, `east`, `west`, `north`, `back`, `start`, `left_shoulder`, `right_trigger`, `dpad_up`, ...; `none`). A value the game doesn't know keeps the default. The launcher's Buttons tab (Settings) sets all but `fast_forward` |
| `online_address`, `online_port` | last host joined and UDP port (ONLINE menu, F9 dialog) |
| `match_server` | matchmaking server (`host[:port]`, default port 7847) for Quick Match and room codes; default: the project's public server; empty = direct play only |
| `log_level` | 0 = errors only, 1 = warnings (default), 2 = live status log + console window |

## Controls

Keyboard (player 1), by default: arrows = D-pad, Z = ✕, X = ○, A = □, S = △, Q/W = L1/R1, E/R = L2/R2,
Enter = Start, Backspace or Right Shift = Select, hold Tab = fast-forward. Every PlayStation button, on the keyboard
and on controllers, can be moved in the launcher (Settings, Buttons: click a key slot and press the new key;
Reset tab restores the defaults) or with `key_*` / `pad_*` in `teambuddies.ini`, fast-forward only there
(`key_fast_forward`, `pad_fast_forward`); button prompts show the keys you chose.
Controllers (Xbox, DualShock 4, DualSense, Switch Pro and other SDL-supported pads,
hot-pluggable) are players 1–4; the first shares player 1 with the keyboard. Button prompts in menus switch
between PlayStation, Xbox and keyboard glyphs to match the device you last used.

Hotkeys: F1 anti-aliasing, F2/F3 internal resolution, F4 widescreen hack, F5 smooth output, F6 aspect ratio,
F7 texture filtering, F8 true color, F9 online play, F10 frame rate (original / the configured rate),
Shift+F10 FPS counter, F11 or Alt+Enter fullscreen, F12 screenshot (`screenshots\`), hold Tab (or the key set for fast-forward) to fast-forward.

## Online play (2-6 players, work in progress)

Online play is experimental and still being worked on: expect connection problems or desyncs, and report them
with every player's `teambuddies.log`.

On the main menu pick *ONLINE* (right of *MULTI*), then *HOST GAME*, *JOIN GAME* or *QUICK MATCH*. The
host's address is typed on the keyboard (Enter connects, Esc goes back) or with a controller (up/down change the
last character, right adds one, left deletes). F9 opens the same choice as a window (there the address is asked
by a desktop dialog: `zenity` or `kdialog` on Linux). Or start it with `TeamBuddies.exe --host [port]` /
`--join <address>[:port]` (`--delay N` overrides the input delay, up to 15 frames).
Everyone then waits in the waiting room on the main menu, without leaving the game: it shows the room code or
address, the player slots with each player's ping and whether they are ready, and the progress while the
host's memory cards are sent. The host is player 1; the others become players 2-6 in the order they join. When
everyone is ready the host presses the start button shown on screen. The waiting room says *STARTING* for a
moment while every PC gets the game ready, then the session begins. The leave button shown on screen leaves the
waiting room. During a session, *ONLINE* offers
*LEAVE SESSION*.
With a matchmaking server (`match_server`, by default the project's public one; you can run your own
`server/tbmatch`), *QUICK MATCH* puts up to 6 players in one game and picks the host. *HOST GAME* then gets a
5-letter room code (shown in the waiting room) for up to 6 players; the others type it in *JOIN GAME* instead of an address. No port
forwarding is needed: players find each other through the server, and those who still can't reach the host are
passed along by the server. If the server can't be reached, *HOST GAME* hosts without a code. Command line:
`--quick [port]`, `--room [port]`, `--code <CODE>`, `--server <host[:port]>` (overrides `match_server`).
Everyone needs the same disc image and the same version. Once in the session the game opens *Battle Select* by
itself: player 1 picks the battle type, map, limit and toys while the others watch, then presses *NEXT*. On
*Team Select* everyone picks a colour (left/right) and presses the *READY* button shown on screen; there are no
strength stars to set, every team plays at full strength (with 5 or 6 players the screen shows all six side by side).
When everyone is ready, player 1 presses *START*; *BACK* returns to Battle Select. With 3 or more
players the session turns the multitap on for everyone. With 5 or 6 players every battle type can be played (Capture with two
neutral teams instead of four),
the last two teams have their own colours, and every map gets two more bases, each with its house and flag. Every team
can have up to four buddies, as with four players. Six Death Match maps (Quarrelsome Quarry to Temple Tantrum) also
get a new version with reshaped ground, moved bases and new crate drop zones. Battle Hill, a two-player map
otherwise, is open too, with four more bases around the middle.
Default port: UDP 7845; each router is asked to forward it via UPnP. The host's port must be reachable (otherwise
forward it manually and allow the game through the firewall); players who cannot reach each other directly are
passed along by the host.
All PCs run the whole game in lockstep and exchange only pad input, so play feels like local multiplayer
with a small input delay chosen from the slowest connection; a RAM fingerprint every 2 s detects desyncs. Each
PC shows only its own player, full screen. The radar map shows the bases and your own buddies, but not the other
players' buddies; with 3 or more players it sits in the top left corner and turns red while your base is under
attack. If a player leaves or loses the
connection, a short message at the top of the screen says so ("Player 3 left", "Player 3 disconnected") and the
others play on; that player's buddies stand still. If only the link between two players breaks, one of the two leaves.
If the host leaves, or only one player is left, the session
ends for everyone and the game continues offline. All players need the same version of the game.

## Problems

If the game crashes or stalls, the reason and a stack trace are written to `teambuddies.log`; attach it (and
`teambuddies.ini`) to a bug report.

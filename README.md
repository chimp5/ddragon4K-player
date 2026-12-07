# Double Dragon 4K Player

**A chimp5 × Claude release.** Made by [chimp5](https://github.com/chimp5) together with Claude, Anthropic's AI.

A standalone Windows player for the 1987 Technos arcade game **Double Dragon** (US set, MAME name `ddragonu`), built for
**true 4K widescreen**:

- **No black borders.** In widescreen the picture is as wide as your screen. The extra space on both sides shows the real
  level, read straight from the game's own world map in ROM. It is not stretched and it is not a blurred fill.
- **Nothing stretched.** Square pixels by default. At 3840×2160 every arcade pixel is an exact 9×9 block
  (240 lines × 9 = 2160), so the arcade's 256×240 picture becomes about 427×240 game pixels across the full screen.
- **The 4:3 view is pixel-identical** to the arcade picture, with widescreen on or off. This is checked by the tests.
- Built-in emulation of the whole board: HD6309 main CPU, HD63701 sub CPU (it builds the sprite lists), 6809 sound CPU,
  YM2151 FM and two MSM5205 ADPCM channels.
- OpenGL rendering (CPU fallback), smart upscaling, optional scanlines, phosphor mask and glow, Xbox-style gamepads,
  save states, 14 seconds of rewind, fast-forward and screenshots.

This repository contains **no game data**. You need your own copy of the MAME `ddragonu` ROM set.

> **Early alpha.** The whole game plays through, but this is a first public build. Expect a few graphics glitches,
> mostly in the widescreen margins. Bug reports with a screenshot (F12) or a save state (F5) are very welcome.

## Screenshots

Taken from the current build, in widescreen. The middle 4:3 part of each picture is exactly what the arcade shows.
Everything to the left and right of it is the real level, read from the game's own map in ROM: not stretched, mirrored
or blurred.

![Mission 1: the opening scene, with the garage and the gang carrying Marian off](screenshots/m1_opening.png)

**Mission 1, the opening.** The garage on the left and the street on the right are in the margins. The gang carrying
Marian off walks all the way out of the widescreen picture before the scene ends.

![Mission 1: a fight at the Wanted-poster wall using the whole picture](screenshots/m1_wanted_wall_fight.png)

**Mission 1, the Wanted-poster wall.** The game stops the camera here until the gang is beaten. In widescreen the fight
uses the whole picture: the player has moved out into the right margin, and the next gang member is walking in from
the edge of the widescreen picture, not appearing from nowhere at the edge of the 4:3 view.

![Mission 1: the alley with oil drums and a gang member lifting a drum](screenshots/m1_alley_barrel.png)

**Mission 1, the alley.** The brick wall on the left and the broken wall on the right are in the margins, and so is
the drum rolling in on the right.

![Mission 2: a fight on the red girders in the warehouse](screenshots/m2_warehouse_fight.png)

**Mission 2, the warehouse.** The hazard-striped pillar on the left and the crates on the right fill the margins while
the fight goes on in the middle.

## Build (Windows, one click)

1. Download the latest release (**Releases** → Source code (zip)), or Code → Download ZIP, and extract it.
2. Put your **`ddragonu.zip`** (the MAME ROM set, still zipped) in the **`roms`** folder.
   If your `ddragonu.zip` is a *split* set (small, with only a few files), it holds just the files where the US version
   differs: put **`ddragon.zip`** (the parent set) in the `roms` folder too. A *merged* `ddragonu.zip`, or a merged
   `ddragon.zip` (it has a `ddragonu` sub-folder inside), works on its own. If anything is missing, the build lists
   exactly which ROMs.
3. Double-click **`build.bat`**.

The build checks every ROM against its CRC32 and embeds the ROMs into **`DoubleDragon4K.exe`**. If no C compiler is
installed, it offers to install the free LLVM-MinGW toolchain with `winget`. The exe contains the game ROMs, so keep it for
yourself and don't share it.

## Controls

| | Player 1 | Player 2 |
|---|---|---|
| Move | Arrow keys | W A S D |
| Punch / Jump / Kick | Z / X / C | F / G / H |
| Coin / Start | 5 / 1 | 6 / 2 |

- **Enter**: quick start (coin + 1P start).
- **Gamepad**: D-pad or stick to move, X/LB punch, A jump, B/Y/RB kick, Back coin, Start start.

Emulator keys:

- **P**: pause. **M**: mute. **F3**: reset.
- **F5 / F7**: save / load state. **F6**: change save slot.
- **Backspace** (hold): rewind. **Tab** (hold): fast-forward.
- **F9**: widescreen on/off. **F11** or **Alt+Enter**: fullscreen. **F12**: screenshot.
- **F1**: help.

Keys can be remapped in Game → Remap controls. Settings are kept in `ddragon.ini`.

## How the widescreen works

The arcade's background is a 512×512 map that the game refills a few columns ahead of the scroll. That isn't enough to
fill a 16:9 screen, so the side margins are drawn from the game's world map in ROM instead. The whole game is one
28×6 grid of 256×256 pages at `$EA44`. Details:

- **Where the arcade view sits:** the game's own camera variables place it in the world (`$0A46` for X, `$0A62` for Y).
- **Which mission:** each page records the mission it belongs to. The margins show the current mission's pages, plus any
  page of a neighbouring mission that the arcade view has itself shown during this one. The neighbouring mission's other
  scenery never appears in the wrong palette.
- **Scenery that changes:** doors that open and walls that get broken through are written by the game as it runs. The
  player remembers every tile the arcade view showed differently from the map, so a broken wall stays broken when it
  scrolls into the margin. It also remembers the colours each tile last had on screen, because the game reuses
  background colours for the scenery ahead once the old scenery has scrolled off. These memories are kept in save states.
- **Level edges:** where the map runs out (the start and end of a mission, the far end of the last room, map below a cliff
  path that the arcade never shows), the widescreen window slides. The arcade view moves off centre instead of showing
  empty space. The score/time display stays centred.
- **Other screens:** on the title, story and high-score screens the margins stay dark.
- **Masks removed:** the game's 8-pixel black border mask is dropped in widescreen.
- **Enemies enter from the edge of the widescreen picture** (Game → Enemies enter from the widescreen edge, on by
  default). The arcade game wakes or places enemies about 8-32 pixels past the edge of its 4:3 view, which in widescreen
  is in the middle of the margin, so they would appear out of nowhere. With this option they wake up, or are placed,
  just past the edge of the actual picture and walk in through the margin. The edge is worked out every frame, because
  the picture slides off centre at the ends of a level.
  - Enemies waiting at fixed places in the level wake up just past the picture's edge instead of at 288 pixels.
  - Enemies the game places next to the screen edge are placed just past the picture's edge instead of 8 pixels out.
  - An enemy whose wave loads when it is already inside the margin is moved out to the edge.
  - Barrels, boxes and rocks that the game creates as the screen scrolls (mission 2's box, mission 3's rocks, mission 4's
    props) are created just past the picture's edge, at their own position in the level.
  - In the opening scene the gang carrying Marian walks all the way off the picture before the scene ends.
  - The game's range checks are widened to the picture, so these characters move and are drawn while they are in the
    margin: the "on screen" test, the distance at which enemies stop acting, and the distance at which they are removed.

  - **Fights use the whole picture.** When the game holds the camera for a fight, the players can walk out into the
    margin on that side, keeping the arcade's distance from the picture's edge (63 pixels on the right, 48 on the left),
    and the enemies follow them there. When the fight is over and the level moves on, nobody is pushed back: the camera
    scrolls on to a player standing out in the margin at its normal speed. The game's other screen-edge rules move with
    the picture too (a player far outside the view is dropped back in the middle, an enemy leaving on the left is
    removed, an enemy landing after a throw is kept near the screen).

  This changes the timing slightly: these enemies have further to walk. It is applied only while widescreen is on. The
  4:3 picture is still identical with widescreen on and off, and save states and replays still match (the tests check
  both settings). Scripted entrances (doors, ledges, Abobo through the wall) are unchanged. With the option off, a
  character is only drawn in the margins after it has been inside the arcade view.
- **Sprites in the margins:** the arcade's sprite X is 9 bits, so a sprite in the right margin and one in the left margin
  can have the same position. The game's object list tells which side each character is on, and all the pieces of one
  character are kept on the same side, so characters are never split between the two margins or flicker between them.

## Known issues (alpha)

- A few graphics glitches remain, mostly scenery or sprites in the widescreen margins (for example a door that can look
  garbled for a moment).
- Everything has been played on Windows 11 only.

If something goes wrong, press **F5** to save a state (it is written next to the exe as `ddragon_state<slot>.sav`) and
open an issue with the file attached. A save state contains no ROM data.

## Tests

In Git Bash, with the ROMs unpacked in `roms/extracted`:

```
./test/run_tests.sh
```

This plays 12,000 frames with random inputs, once with each setting of the edge option, and checks three things:

- The 4:3 picture is identical with widescreen on and off.
- Save, load and replay give the same result.
- No CPU ever runs an undefined opcode.

## Credits and licence

- **Made by:** chimp5 and Claude (Anthropic).
- **Code:** BSD-3-Clause.
- **Hardware details:** from the MAME `ddragon` driver (BSD-3-Clause; Philip Bennett, Carlos A. Lozano, Rob Rosenbrock,
  Phil Stroffolino, Ernesto Corvi, David Haywood, R. Belmont).
- **FM synthesis:** [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles (BSD-3-Clause).
- **Double Dragon:** © 1987 Technos Japan. This project is not affiliated with the rights holders.
- **Screenshots:** taken with this player. They show the game's graphics, which belong to the Double Dragon rights holders.

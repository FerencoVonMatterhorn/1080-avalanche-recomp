# Widescreen, resolution and frame rate

What it takes to show `GTEE01` revision 0 wider, sharper and smoother than the console did. Only races in 16:9 with their 2D
display in proportion, `--wide`, are built in. "Tested" means that it was run; "read" means that it comes from reading the translated code or the renderer.
Addresses are for this revision only.

## In short

| Goal | State | Next step |
| --- | --- | --- |
| 16:9 | One constant widens the race view and the game's own culling. Tested. | Built in as `--wide`, with the 2D display in proportion |
| Higher resolution | The renderer already draws at the window's size. Read. | Let the player choose a height |
| More than 60 frames | The game cannot run faster safely, but the renderer can blend frames in between. Read. | Try it on a PC with a fast screen |

## What the game does

### Display

The game has four video modes, in a table from `0x801AD90C`: NTSC progressive, NTSC interlaced, 50 Hz PAL and MPAL. All
draw 640x448 pixels. `0x80097830` picks one at startup from the TV format and `OSGetProgressiveMode`. The only display
questions found in its texts are "Progressive Scan Mode?" and, in the European languages, one about 60 Hz. **No widescreen
option was found.** (Read.)

Progressive mode would not help here. The picture is taken from the renderer before the video interface, so it is never
interlaced.

### Race camera

Each camera is a block of 1,004 bytes in an array at `0x80233158`.

| Offset | Meaning | Value in the first race | Confidence |
| --- | --- | --- | --- |
| 248 | position | changes | high |
| 412 | projection matrix | | high |
| 484 | vertical field of view in degrees | 90 at one moment of the race | high |
| 568 to 663 | six culling planes: near, far, four sides | | high |
| 664, 668 | far and near distance | 400,000 and 50 | high |
| 672, 676 | viewport width and height | 640 and 448 | high |
| 680 | aspect ratio | 1.3333 | high |

| Address | What it does | Confidence |
| --- | --- | --- |
| `0x800651D0` | sets up a camera, with aspect = width / height x 0.93333 | high |
| `0x8006512C` | changes a camera's viewport and does the same sum | high |
| `0x800A1138`, `0x800A16DC`, `0x800656B4` | build the projection from the field of view, aspect, near and far | high |
| `0x80067AEC` | builds the six culling planes from **the same** field of view and aspect | high |
| `0x8013FC80` | `C_MTXPerspective` | high |

The factor 0.93333 is 448 / 480: it corrects for 448 lines filling a 4:3 screen. It is stored once, at `0x802E2928`, and
only those two functions read it. Projection and culling both follow from it, so widening it does not make scenery vanish
at the sides.

**Tested:** the first race ran twice without graphics for 27,000,000,000 cycles with the same presses, once with a private
copy of `main.dol` whose constant was 1.24444 (0.93333 x 4/3). Afterwards:

| | Original | Changed |
| --- | --- | --- |
| Camera aspect | 1.33333 | 1.77778 |
| Projection, y scale / x scale | 1.33333 | 1.77778 |
| Side culling planes | | opened outwards |
| Top, bottom, near and far planes | | the same |
| Camera position, field of view, frame count, clock | | the same |

The height of the view stays as it was and more shows at the sides.

The same change was also drawn offscreen on Linux, up to 27 seconds into the race. The renderer switched to 16:9 by itself
(`[aspect] game projects at 16:9`). Next to the original at three
same moments, riders and scenery have the same size and place, and more shows on both sides without gaps. In all six wide
frames looked at, full-screen effects (the letterbox bars before the start, the red flash) cover the
whole width. By itself this change leaves the 2D display a third too wide; the next section is about that.

### 2D display

`src/game/wide.c` puts it right while the game runs, without changes to the game's code. The runner already gets control at
every function entry; with `--wide` it uses that at eight functions, listed in `src/game/gtee01.h`.

A 2D scene is a tree of named groups with objects in them. `0x8001ECDC` loads the shared projection (see below) for a
scene, `0x8001F9D4` and `0x8001F8E8` go through the groups, and `0x8001EF3C` draws one object. The display's scene is at
`0x80283FF8`; its groups have names such as `Map`, `Speed`, `1Health` and `Balance Meter`. (High.)

While a race is drawn, each object gets a projection that is three quarters as wide and keeps one point in place:

| What | Point |
| --- | --- |
| Time, best time, score, power, damage, lives | left edge |
| Speed, position, map, coins, trick score, "Replay" | right edge |
| Countdown, jump and balance meters, messages, pause menu, results | middle |
| The panel for the buttons in the corner of the pause menu and results | left edge |
| `Passing`, which may point at a rider | its own place |
| Anything as wide as the screen or exactly half of it | keeps its full width |
| With three or four players | the edges and middle of each player's quarter |

The fade between two states, the blur and everything else with the shared projection but outside these scenes keep the
full width. The marker above the opponent is drawn with the race camera and needs no change.

Frames without a race (menus, movies, loading screens) are shown in 4:3 with bars at the sides. The front end's own 3D
scene projects at 4:3, so this is what it is made for. `DOL_ASPECT` still overrides the shape of the picture.

**Tested** offscreen on Linux: the first match race from the flyover to the results of a lost race, with the pause menu, and
the start of races with two and four players. Without graphics, 55.6 guest seconds of that race gave the same sound and the
same RAM apart from the shared projection as `--wide` did before; without `--wide` all of the RAM is the same. Replays, LAN
play, the other game modes and the results of a won race were not run; for them the places come from the game's files.

### Other 4:3 places

- `0x800EDDE4`, the front end's 3D scene, stores 1.33333 in its camera itself (constant at `0x802E3E1C`). `0x800EBCBC`
  reads the same constant.
- `0x800D58C0`, `0x800D176C` and `0x800D069C` build projections with their own 1.33333. What they draw is not known.
- `0x80106040` stores another 1.33333 (`0x802E4028`); its purpose is not known.
- Menus and most 2D drawing share one 640x448 projection at `0x802266D0`, built once by `0x80040900` and loaded by
  `0x80040D3C` and `0x8001ECDC`. In 16:9 everything drawn with it becomes a third wider.
- `0x800CA8EC`, `0x8006EEF4`, `0x800B71B0`, `0x800E8138` and `0x8003A820` build 2D projections of their own.

### Frame rate and game speed

- One pass of the main loop (`0x8003FCAC`) runs the update and the drawing of the current state once each. There is no
  separate logic rate. (High.)
- `frame_end` (`0x80097D94`) counts the screen refreshes since the last frame and stores 60 divided by that count. The
  loop turns it into a time step, never below 20 frames per second. Below 20 the game slows down. (High.)
- The rate is at `0x802DF608` (whole number) and `0x802DF60C`, the time step at `0x802DF610`. Other forms at `0x802DF614`,
  `0x802DF618` and `0x802DF61C` count in sixtieths.
- About 98 functions use the time step, so 30 and 60 frames per second play at the same speed. (High that it is meant so;
  not compared.)
- `0x80098118` sets the lowest number of refreshes per frame. The usual target is 60. State 2 asks for 30, and so does
  `0x800CE6A8`, which is the seventh entry in a table of track triggers at `0x801B53CC` and only acts with one player. So
  some places on a track may run at 30 on purpose. (Medium.)
- In the test race the game ran at 60: 1,218 frames in 20.30 seconds of race clock.

**The game's own rate cannot simply be raised above 60.** The rate comes from whole screen refreshes, and 13 functions
use 60 / rate as a whole number, which becomes 0 above 60.

## What the renderer can do already

From GXRuntime's Aurora backend, `include/gxruntime/aurora_backend.h`. (Read; only the aspect detection was run.)

| Function | Effect |
| --- | --- |
| `dol_aurora_set_aspect_mode` or `DOL_ASPECT` | 4:3, 16:9, 21:9, 32:9 or stretch. By default it shows 16:9 once most 3D draws project at 16:9 for ten frames |
| `dol_aurora_set_render_height` | draws an exact number of lines; 0 means the window's size, which is the default |
| `dol_aurora_set_widescreen_hud` | moves HUD parts to the screen edges, but only if the game squeezes its HUD into the middle |
| `dol_aurora_set_frame_rate` | on a screen faster than 60 Hz, draws blended frames in between the game's |
| `dol_aurora_set_anisotropy` | sharper textures at a slant, such as snow |

Setting the aspect mode to 16:9 without changing the game only stretches the 4:3 picture.

## Plan

1. **`--wide`, off by default: done.** After `main.dol` is loaded into RAM, also after a soft reset, the word at
   `0x802E2928` must be `3F6EEEEF` and becomes `3F9F49F5`. The runner tells the renderer when to show 16:9.
   Risks: replays and other tracks are untested, and drawing more scenery costs some speed.
2. **Render height.** Add a setting that calls `dol_aurora_set_render_height`, and one for anisotropic filtering.
   Risks: effects that copy the picture and read it back were made for 640x448 and can blur or shift. The menus' textures
   stay as they are.
3. **Front end in 16:9.** Menus are shown in 4:3 now. To widen their 3D scene, do the same with `0x802E3E1C`. Leave the three projections of unknown purpose until someone has
   seen what they draw.
4. **HUD proportions: done,** see "2D display" above. The renderer's own HUD option guesses from the position of each
   draw and is switched off.
5. **Frames in between.** Offer `dol_aurora_set_frame_rate` as an option. It adds up to one game frame (17 ms) of delay.
   Risks: camera cuts, snow and particles may smear, and places where the game drops to 30 may look uneven. It needs a
   real screen above 60 Hz to test, and vertical sync on.

A real rate of 120 would need a second look at all functions that count frames. That is a large job with a risk of
changing the physics, so it is not recommended.

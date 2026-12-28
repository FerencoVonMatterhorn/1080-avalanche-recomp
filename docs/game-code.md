# The game's own code

How `GTEE01` revision 0 is put together outside Nintendo's SDK. [startup.md](startup.md) covers the SDK and the boot.

Everything here was read from the translated code and from strings in `main.dol`, then compared with traces of scripted
runs without graphics. "Seen" means that a trace shows the function running at the expected moment. The confidence levels
are those of startup.md: "high" means that the code's own text names the function, "own name" is a name made up here for
code whose role is clear, and "medium" means that the role is likely but not checked. No official symbols were used.

`tools/gtee01-game.map` holds the 198 functions rated high or own name, in the format of `tools/gtee01.map`.
The runner takes one `--map`, so join the two files to use both:

```sh
cat tools/gtee01.map tools/gtee01-game.map > build/all.map
```

## Main loop

`main` calls `game_init` once and then `game_state_run` for ever. `game_state_run` stays in one state until another is
pending. The current state is at `0x802E0EE8`, the pending one at `0x802E0EE4`. A pending state of -1 enters the same state
again; this is how a race restarts.

Each state has five handlers, in five tables of 14 pointers:

| Table | When it is called |
| --- | --- |
| `0x801A0CF8` | Enter, once. Skipped when the pending state is -1. |
| `0x801A0D30` | First frame, once, after enter |
| `0x801A0D68` | Update, every frame |
| `0x801A0DA0` | Draw, every frame after update |
| `0x801A0DD8` | Exit, once. Skipped when the pending state is -1 or 10. |

One pass of the loop reads the pads, checks the reset button and the disc drive, updates rumble and sound, works out the
buttons and the time step, and then calls update, draw and `frame_end`. In LAN play it also exchanges pads
with the other consoles first and skips update and draw while data is missing.

## States

| State | What it is | Next state | Checked |
| --- | --- | --- | --- |
| 0 | Nintendo logo | 6 | seen at 0.1 s |
| 1 | Front end: title and all menus | 6, 7, 8, 11, 13 | seen from 8.9 s |
| 2 | Before the race: course flyover with its title | 3, on A, Start or at the end | seen at 35.1 s |
| 3 | Race, pause menu and results | 1, 8, 11 or itself | seen from 37.2 s |
| 4 | Watching a replay | 1 or itself | not run |
| 5 | Sound test: volumes and output mode | 1 | not run; nothing found that asks for it |
| 6 | Intro movie `e3movie.thp` | 1 | seen at 4.4 s |
| 7 | Second movie `choke-video.thp`, asked for by the sound options | 1 | not run |
| 8 | Memory card screen, on top of another state | the state behind it, or 9 | seen from 12.0 s |
| 9 | Loading for a replay from the memory card | 4 | not run |
| 10 | Transition: fades from one state to another | the target | seen from 8.0 s |
| 11 | Loading a course | 2 | seen at 32.7 s |
| 12 | Loading for a replay (inference) | 4 | not run; nothing found that asks for it |
| 13 | Credits | 1 | not run |

The times are from a scripted run into the first match race. 8 of the 14 states ran in it. In that run
memory held state 1 with screen 4 in the main menu, and state 3 with game mode 0 in the race. Most changes go through state 10: `state_change_request` stores the target and makes 10 pending, and
the transition calls the handlers of the old and the new state itself. So the current state is 10 while two states overlap.

## Menus

State 1 has 13 screens, chosen by the number at `0x802E0210` through a jump table at `0x801FA50C`.

| Screen | What it is | Checked |
| --- | --- | --- |
| 0 | Character | seen, 26.7 s |
| 1 | Snowboard | seen, 29.1 s |
| 2 | Title | seen, 8.9 s |
| 3 | Course, with separate code for multiplayer | seen in trick attack, time trial, gate challenge and multiplayer |
| 4 | Main menu | seen, 19.2 s |
| 5 | Multiplayer set-up | seen in a two-player run and over LAN |
| 6 | Nothing | |
| 7 | Options, with sound settings and code entry | seen in a separate run |
| 8 | Match race difficulty | seen, 22.9 s |
| 9 | Records | seen in a separate run |
| 10 | LAN | seen in a separate run with `--lan` |
| 11 | Memory card | not run |
| 12 | Replays | seen in a separate run |

A match race goes 2, 4, 8, 0, 1 and then to state 11.

## Game modes

The number at `0x8026DE34` is the main menu's choice and stays the game mode afterwards. The file loader picks a folder
of the course from it, which is the evidence for the first four.

| Mode | Folder | Meaning |
| --- | --- | --- |
| 0 | `Match` | Match race |
| 1 | `Gate` | Gate challenge |
| 2 | `Time` | Time trial |
| 3 | `Stunt` | Trick attack |
| 4 | by number of players | Multiplayer |
| 5 | by number of players | LAN |
| 6, 7, 8 | | Records, replays, options (menu only) |

## Data

| Address | What it is | Confidence |
| --- | --- | --- |
| `0x8026DDE8` | Start of the game settings, called `gGameInfo` in an assert text; first word is the number of players | medium |
| `0x8026DDF4` | Character of player 1 (`0x8026DE04`: board) | medium |
| `0x8026DE34` | Game mode | high |
| `0x8026DE38` | Course, the first number in `Crs%02d_%02d` file names | high |
| `0x8026DE3C` | Run, the second number | high |
| `0x802342E8` | Pads as PADRead returns them, 12 bytes for each of 4 | high |
| `0x80234368` | Buttons of the last frame, one word per pad | high |
| `0x80234378` | Buttons held now | high |
| `0x80234388` | Buttons just pressed | high |
| `0x80234398` | Buttons just released | high |
| `0x802343A8` | Buttons just pressed, repeated while held (after 20 frames, then every 5); most menus use this one | high |
| `0x802710E8` | First rider; each takes `0x23BC` bytes | medium |
| `0x802899A0` | The running transition: type, target, old state, fade | medium |

In the button words the low half is the pad's own button mask. The high half holds the control stick as directions, set
beyond 50 units.

## Functions

### Main loop and states

| Address | Name | Confidence | Evidence |
| --- | --- | --- | --- |
| `0x800E7874` | `state_change_request` | own name | takes a transition type, target state, fade times and flags; stores them and makes state 10 pending |
| `0x800E78C8` | `transition_start` | own name | fills the transition record at `0x802899A0`; does nothing if one is running |
| `0x80097830` | `system_init` | own name | called by game_init; calls OSInit, DVDInit, VIInit, PADInit and CARDInit through `0x800D5E20` |
| `0x80098198` | `NSTAlloc` | high | its assert text names it; wraps the OS heap; 79 callers |
| `0x80098200` | `NSTFree` | high | its assert text names it; 88 callers |
| `0x800750EC` | `wait_tick_reset` | own name | called in every loading wait; watches the reset button and restarts the console |
| `0x80098590` | `disc_error_check` | own name | polls the drive status and shows the "Disc Cover is open" family of messages |

### State handlers

| Address | Name | Confidence | Evidence |
| --- | --- | --- | --- |
| `0x800CF334` | `logo_enter` | own name | state 0; loads `misc/logo.geo`, `.tpl` and `.scb` |
| `0x800CF418` | `logo_update` | own name | state 0; asks for state 6 when its script ends |
| `0x800CF470` | `logo_draw` | own name | state 0 |
| `0x800CF3D8` | `logo_exit` | own name | state 0; frees what logo_enter loaded |
| `0x800EBCBC` | `frontend_enter` | own name | state 1; clears the menu variables and loads the menu scene |
| `0x800ECDF4` | `frontend_update` | own name | state 1; jump table over the menu screens at `0x801FA50C` |
| `0x800EDDE4` | `frontend_draw` | own name | state 1 |
| `0x800ECB0C` | `frontend_exit` | own name | state 1; frees the scene and copies the choices for the race |
| `0x80074E70` | `prerace_enter` | own name | state 2; loads `sound/voicelist.dat` |
| `0x80074EB0` | `prerace_update` | own name | state 2; asks for state 3 when A or Start is pressed or the flyover ends |
| `0x80075074` | `prerace_draw` | own name | state 2; race_draw plus the course title |
| `0x80075098` | `prerace_exit` | own name | state 2 |
| `0x8006DC90` | `race_start` | own name | state 3, also used by 2 and 4; resets riders, camera, HUD and effects |
| `0x8006E2D8` | `race_update` | own name | state 3, also used by 2 and 4; runs pause menu, riders, rules, camera and collision once per frame |
| `0x8006E96C` | `race_draw` | own name | state 3, also used by 2 and 4 |
| `0x8006F2F4` | `race_exit` | own name | state 3, also used by 4; frees everything and logs the heap after each step |
| `0x800B7804` | `replay_start` | own name | state 4; sets replay mode 2, then race_start |
| `0x80032F50` | `sound_test_enter` | own name | state 5; copies the volumes |
| `0x80032FB4` | `sound_test_update` | own name | state 5 |
| `0x8003319C` | `sound_test_draw` | own name | state 5; prints BGM, SFX and VOICE VOLUME and SFX OUTPUT |
| `0x800CD3C8` | `movie_state_first_frame` | own name | states 6 and 7 |
| `0x800CD4A0` | `movie_state_update` | own name | states 6 and 7; asks for state 1 at the end or when A or Start is pressed |
| `0x800CD5B8` | `movie_state_draw` | own name | states 6 and 7 |
| `0x800CDB40` | `movie_state_exit` | own name | states 6 and 7; closes the player |
| `0x800D6180` | `card_screen_enter` | own name | state 8 |
| `0x800D6280` | `card_screen_update` | own name | state 8; also runs the update handler of the state behind it |
| `0x800D640C` | `card_screen_draw` | own name | state 8; draws the state behind it first |
| `0x800D64C0` | `card_screen_exit` | own name | state 8; can also call the exit handler of the state behind it |
| `0x800D5FC8` | `card_screen_open` | own name | makes state 8 pending and remembers the current state |
| `0x800E8D70` | `loading_enter` | own name | states 9, 11 and 12; clears race data, starts the loading screen |
| `0x800E9100` | `loading_update` | own name | states 9, 11 and 12; loads in steps, then asks for state 4 (from 9 or 12) or 2 (from 11) |
| `0x800E9614` | `loading_draw` | own name | states 9, 11 and 12 |
| `0x800E9634` | `loading_exit` | own name | states 9, 11 and 12; calls race_init |
| `0x800E79E0` | `transition_enter` | own name | state 10; runs the enter handler of the target when needed |
| `0x800E7B50` | `transition_first_frame` | own name | state 10; plays `transition_in` / `transition_out` sounds |
| `0x800E7C60` | `transition_update` | own name | state 10; runs the update handler of the state it covers, moves the fade |
| `0x800E8138` | `transition_draw` | own name | state 10; draws the covered state, then the fade |
| `0x800E8858` | `transition_exit` | own name | state 10; runs the exit handler of the old state |
| `0x800CF4B8` | `credits_enter` | own name | state 13; loads `Misc/Credits.TPL`; loading calls it too |
| `0x800CF928` | `credits_first_frame` | own name | state 13; race_start calls it too |
| `0x800CFA60` | `credits_update` | own name | state 13; race_update calls it too |
| `0x800CFE14` | `credits_draw` | own name | state 13; race_draw calls it too |
| `0x800CF9BC` | `credits_exit` | own name | state 13; race_exit calls it too |

### Menus

| Address | Name | Confidence | Evidence |
| --- | --- | --- | --- |
| `0x800EE68C` | `menu_title` | own name | screen 2; asks for state 6, the movie, after a wait |
| `0x800EE858` | `menu_main` | own name | screen 4; changes the game mode at `0x8026DE34` |
| `0x800F16D8` | `menu_match_difficulty` | own name | screen 8; seen right after MATCH RACE; uses the hard and expert badges |
| `0x800EF578` | `menu_character` | own name | screen 0; changes the character at `0x8026DDF4` |
| `0x800F0714` | `menu_board` | own name | screen 1; board number at `0x8026DE04`; asks for state 11 |
| `0x800F23E8` | `menu_course` | own name | screen 3 for one player; asks for state 11 |
| `0x800F38DC` | `menu_course_multi` | own name | screen 3 for modes 4 and 5; asks for state 11 |
| `0x800F60C4` | `menu_options` | own name | screen 7; ran in the options test |
| `0x800F72AC` | `menu_options_sound` | own name | called by menu_options; changes the volumes; can ask for state 7 |
| `0x800F6C1C` | `menu_options_code` | own name | called by menu_options; reads a password; can ask for state 13 |
| `0x800F8090` | `menu_records` | own name | screen 9; ran in the records test |
| `0x800F977C` | `menu_replays` | own name | screen 12; ran in the replays test; opens the card screen |
| `0x800F5D7C` | `menu_card` | own name | screen 11; opens the card screen |
| `0x800F4640` | `menu_multi_players` | medium | screen 5; handles the number of players; ran with `--lan` |
| `0x800FE410` | `menu_lan` | medium | screen 10; takes the network mutex; ran with `--lan` |
| `0x8009ACBC` | `pause_menu` | medium | called by race_update; texts for Change Character, retire and results; can request state 10 |
| `0x8009BB14` | `pause_menu_multi` | medium | the other branch of the same call, with "Quit" per player |

### Loading

| Address | Name | Confidence | Evidence |
| --- | --- | --- | --- |
| `0x800E8ECC` | `load_begin` | own name | riders, HUD tips, pause and results screens, level file |
| `0x800E89E4` | `load_level_files` | own name | builds the `.LVL` names from course, run and game mode |
| `0x800E8FA8` | `load_course_parts` | own name | calls about 20 loaders for the parts of a course |
| `0x800E9700` | `race_init` | own name | calls the init function of every race system; text "GameInit End" |
| `0x80087998` | `load_rider_files` | own name | builds the `Player/player%d` model, material and texture names |
| `0x8006FE8C` | `load_object_file` | own name | picks the Match, Gate, Time or Stunt folder from the game mode |
| `0x80070B84` | `load_object_lights` | own name | `objLight` files |

### Race

| Address | Name | Confidence | Evidence |
| --- | --- | --- | --- |
| `0x80088010` | `riders_init` | own name | loops over the riders and calls the function that sets one up |
| `0x8008829C` | `riders_reset` | own name | called by race_start |
| `0x8008C15C` | `riders_update` | own name | called by race_update; computer riders, then movement |
| `0x8008A684` | `rider_move` | medium | called by riders_update; leads to the collision code |
| `0x80082BF0` | `rider_ai_update` | own name | called by riders_update; leads to the code of `snowAi.c` |
| `0x80095898` | `race_rules_update` | own name | called by race_update |
| `0x80095D70` | `race_rules_step` | own name | checkpoints, gates, win, lose and retire voices; installs the end-of-race functions |
| `0x8006F81C` | `race_countdown` | own name | countdown and finish voices, called by race_update |
| `0x800656B4` | `race_camera_update` | own name | called by race_update; `camera_lr` sounds |
| `0x8004BE50` | `avalanche_update` | medium | called by race_update; leads to the functions of `1080Avalanche.c` |
| `0x800B89B4` | `hud_start` | own name | finds the HUD parts by name (time, score, distance) |
| `0x8006FE0C` | `race_restart` | own name | asks for target -1, which enters the same state again |

### Input, saving and sound

| Address | Name | Confidence | Evidence |
| --- | --- | --- | --- |
| `0x800697C4` | `input_update` | own name | called once per frame after the pads are read; has branches for LAN play |
| `0x8006A1E8` | `input_clear` | own name | clears the five button arrays at `0x80234368` |
| `0x8006A37C` | `input_edges` | own name | fills the five button arrays described under "Data" |
| `0x800D5E20` | `save_init` | own name | calls CARDInit and checks the save file sizes |
| `0x800D724C` | `save_check_sizes` | own name | text "Save file type ... is TOO BIG" |
| `0x800D7CD0` | `save_build_file` | own name | puts title, comment, banner and icon in the save buffer; ran while the save was created |
| `0x800D7ADC` | `save_write` | own name | calls DCStoreRange and CARDWriteAsync |
| `0x80032904` | `sound_play_name` | own name | takes the name of a sound; 93 callers |

## Names from the game's own text

The release still contains assert messages, many with the name of their function and source file. The 110 functions
below contain exactly one such name, near their start, and no other function contains it. **A function that the compiler
merged into its only caller would look the same**, so a few of these may really name a part of the function.

| Source file | Functions |
| --- | --- |
| `quickView.c` | `QvSceneLoad` `0x800057D4`, `QvSceneInit` `0x80005B04`, `QvDrawInit` `0x80005EAC`, `QvSetTevDefault` `0x80006364`, `QvSetTevSetup` `0x80006620`, `QvSetIndirectMode` `0x80006994`, `QvInitGexScene` `0x800074EC`, `QvInitTexPalette` `0x8000753C`, `QvInitGexMatLib` `0x80007668`, `QvLinkGexMatLibScn` `0x800076B8`, `QvLinkGexMatLibTpl` `0x80007720`, `calcTexAnimMtx` `0x800078F4`, `calcTexProjMtx` `0x80007BF0`, `calcTexGenMtx` `0x80008164`, `QvLoadInit` `0x800082F8`, `QvGetCmprTexColor` `0x80009840` |
| `qvPatch.c` | `QvPatchInit` `0x8000C350`, `QvPatchUpdate` `0x8000CA44` |
| `qvMesh.c` | `QvMeshDrawInit` `0x8000D8D0`, `QvMeshDrawPri` `0x8000DFF0`, `QvMeshDrawIdxPri` `0x8000E400` |
| `qvObjInst.c` | `QvObjInstDrawIdx` `0x8000F8E4`, `QvObjInstDrawListPtr` `0x8000FA08` |
| `qvAnim.c` | `QvAnimLoadData` `0x8000FFB4`, `QvAnimLinkData` `0x80010500`, `QvAnimDraw` `0x80011858`, `QvSkinStitchInit` `0x80012480`, `QvSkinInit` `0x8001284C` |
| `qvParticle.c` | `UpdatePtclSystem` `0x80016BD8` |
| `qvLight.c` | `QvLightAccessFile` `0x80019720`, `QvLoadLightFile` `0x80019794`, `QvLightLoadFileToBuffer` `0x800197F0`, `QvLightInitFromBuffer` `0x80019854` |
| `qvGameObj.c` | `InitGobjPtcl` `0x8001AE44`, `ConvertPathCtrlPointsToPolynomial` `0x8001C90C`, `CalcPathLength` `0x8001CC3C` |
| `geoExporterMisc.c` | `GexSwapEndianTEV` `0x80023B20`, `GexSwapEndianIndirect` `0x80023B68`, `GexSwapEndianTexGenMtx` `0x80023BEC`, `GexSwapEndianProjector` `0x80023C58`, `GexSwapEndianCustMtx` `0x80023CD8`, `GexSwapEndianMat` `0x80023D44`, `GexSwapEndianObject` `0x80023D84`, `GexSprite` `0x80023E30`, `GexSwapEndianLight` `0x80023E78`, `GexSwapEndianNode` `0x80023EB8`, `GexSwapEndianPtclEmit` `0x8002413C` |
| `breakable.c` | `LoadQvBreakableModelFromBuffer` `0x80024A24`, `InitBreakablePtcl` `0x80024BCC`, `SetFragments` `0x800257D8` |
| `NSTMath.c` | `encryptData` `0x80027F9C`, `dataToStr` `0x80029060`, `strToData` `0x80029668` |
| no file name | `CrashFromOB` `0x8003E55C`, `StartTimer` `0x8004071C`, `EndTimer` `0x80040880`, `setupGameInfoFromPassword` `0x800F67DC` |
| `1080Collide.c` | `FindClosestPoly` `0x80044DAC`, `FindClosestEnvTri` `0x80044F68`, `FindClosestEnvPatch` `0x80045534`, `GridCollObjectsInit_General` `0x80049314`, `UpdateGobjGridCollObj` `0x8004A40C` |
| `1080Avalanche.c` | `AvalGetOrientation` `0x8004CDF0`, `avalInitData` `0x8004D1B8`, `avalInitBase` `0x8004D4D0`, `avalInitWave` `0x8004D63C`, `avalInitFront` `0x8004D73C`, `avalInitMesh` `0x8004DA24`, `avalInitPtclEmit` `0x8004E308`, `getPtclEmitIndex` `0x8004E3F8`, `avalInitPtclEmitFill` `0x8004E4F0`, `avalInitPtclEmitCopy` `0x8004E670`, `avalInitCollGrid` `0x8004E7AC`, `avalUpdateTexMtx` `0x800505A8`, `addIdxToGrid` `0x80051AB8`, `avalDrawPtclListFront` `0x8005309C`, `avalDrawPtclListLeft` `0x80053398`, `avalSetRail` `0x80053E34` |
| `1080Occ.c` | `OccInit` `0x80053EFC` |
| `1080EnvShadow.c` | `EnvShadInit` `0x80054D6C` |
| `culling.c` | `SetGridClipDist` `0x8006A808`, `InitWorldGrid` `0x8006A8F4` |
| `gameObj.c` | `GetHeaderPosForSubFile` `0x80070E10`, `SetUpObjContents` `0x80071C74`, `SetPointerInOBJ` `0x80072094`, `LoadQvGameObjModelFromBuffer` `0x800721DC` |
| `multiGameRace.c` | `InitMGRSession` `0x80074A0C` |
| `SBCollide.c` | `CheckPointToPolyCollision` `0x8007D0F4`, `CheckSphereToPolyCollision` `0x8007D29C` |
| `snowboarder.c` | `SBdrSetupFakieTextures` `0x8008DA38`, `SBdrChangeTextures` `0x8008DB5C`, `SBdrLinkPtclTpl` `0x80092544` |
| `gamecube.c` | `InitDVDStatus` `0x800983B8`, `CopyFromSRAMToARAM` `0x80099CB4` |
| `waterdrop.c` | `WaterDropInit` `0x800B69A0` |
| `results.c` | `CreateResultPassword` `0x800C5584` |
| `screenfx.c` | `BlurInit` `0x800CC6F0` |
| `triggerData.c` | `trgAvalanche` `0x800CE07C` |
| `aseCam.c` | `InitCameraData` `0x800D11BC` |
| `AEKeyframe.c` | `InitAEAnimList` `0x800E4ADC` |
| `newPhys.c` | `AllocCloth` `0x800EA378` |
| `spinfx.c` | `SpinFXInit` `0x800EAC60` |
| `skinAnim.c` | `SkinAnimSetParms` `0x8010637C`, `SkinAnimSetInterpNum` `0x80106444`, `SkinAnimSetInterp` `0x801064FC`, `SkinAnimInit` `0x801065EC`, `skinAnimFunc0` `0x80107D90`, `skinAnimFunc1` `0x80107FD4`, `skinAnimFunc3` `0x8010878C`, `ConvVtxColToWeight` `0x8010912C` |

In these the text comes later in the function, so the name is less certain. They are not in the map.

| Address | Text | Source file |
| --- | --- | --- |
| `0x80008888` | `QvInitLevelFile` | `quickView.c` |
| `0x80008C98` | `QvSceneAccess` | `quickView.c` |
| `0x8000B294` | `generatePatchDL` | `qvPatch.c` |
| `0x80016EF0` | `DrawPtclSystem` | `qvParticle.c` |
| `0x80024748` | `BreakableObjInit` | `breakable.c` |
| `0x80024FD4` | `BreakableObjUpdate` | `breakable.c` |
| `0x8003DF94` | `PerformCrash` |  |
| `0x8004A090` | `SetUpNewGridCollObjIdxArray` | `1080Collide.c` |
| `0x8004AC50` | `EnvInit` | `1080Env.c` |
| `0x8004DD84` | `avalInitMeshDL` | `1080Avalanche.c` |
| `0x80051B9C` | `avalUpdateCollGrid` | `1080Avalanche.c` |
| `0x80055690` | `EnvShadGetColor` | `1080EnvShadow.c` |
| `0x80071368` | `GameObjectInit` | `gameObj.c` |
| `0x80072DDC` | `GameObjectUpdate` | `gameObj.c` |
| `0x800763CC` | `SBAnimatorMgrDamage` | `sbAnim.c` |
| `0x8007A44C` | `updateAvalWithSBoarder` | `SBCollide.c` |
| `0x8007EF24` | `SBdrCheckGridCollObjCollision` | `SBCollide.c` |
| `0x80084090` | `EndZoneDataCheckStopLine` | `snowAi.c` |
| `0x800884C0` | `SBdrInit` | `snowboarder.c` |
| `0x800A1D64` | `getCameraTargetInfo` | `replay.c` |
| `0x800AC924` | `SprayInit` |  |
| `0x800C8038` | `CountDownInit` | `countdown.c` |
| `0x800CF59C` | `CreditsInit` | `credits.c` |
| `0x800D0D40` | `calcCamToPicPos` | `credits.c` |
| `0x800D3334` | `LoadScrLoad` | `loadScreen.c` |
| `0x80108C50` | `SkinAnimPreUpdate` | `skinAnim.c` |

## Open questions

- Who asks for states 5 and 12, if anyone.
- What the race does after the finish. `race_rules_step` installs `0x800A7230` and `0x800A80D8`, which use the sound
  `end_race_shutter` and can ask for state 1. The first one runs when a race is over; the second has not been seen running.
- Where the number of the race in a match challenge is kept.
- Where the riders' fields are. Only the size of the record comes from the code.

# Files on the disc

A survey of the files on `GTEE01` revision 0. "Checked" means that the rule held for every file of that type on the disc.
"Inference" means that names, sizes or a few examples suggest it. No file contents are kept in this repo.

`tools/list_disc.py` lists every file with its offset and size. It only reads the image. `--sort offset`, `size` or
`path` changes the order, which otherwise is that of the disc's file table.

```sh
python3 tools/list_disc.py game.iso
```

## Overview

The table has 5,110 entries: 4,354 files (1,289,034,723 bytes) and 756 folders, counting the root. Apart from
`opening.bnr`, everything is in `1080Data`.

| Folder | Files | Bytes | What it holds |
| --- | --- | --- | --- |
| (directly in `1080Data`) | 7 | 318,453,054 | Two movies, two animation packs, the publisher logo |
| `LevelData_LVL` | 885 | 389,854,292 | 177 level packs and lists of what is in them |
| `MEMCARD` | 16 | 2,660,624 | Memory card screens in six languages, save icons |
| `Misc` | 31 | 10,091,737 | HUD, logo, credits, 14 short movies in `THP` |
| `Player` | 350 | 19,741,412 | Five characters with their costumes, 67 board textures |
| `RepData` | 2 | 44,368 | One recorded demo |
| `Tricks` | 2 | 1,908 | Trick table |
| `UI` | 356 | 47,834,417 | Menus, results, pause, tips, awards |
| `boarddata` | 14 | 247,323 | Physics and AI settings as text |
| `fade` | 7 | 555,579 | Screen transitions, "game over" |
| `loadScr` | 241 | 17,640,231 | Loading screens |
| `objs` | 2,345 | 57,274,012 | Course objects, one folder each |
| `script` | 16 | 13,462 | Ten small numbered scripts and a few state scripts |
| `sound` | 81 | 424,615,808 | 78 streamed tracks, one sound bank, a voice list |

1,344 files (1.2 MB) are leftovers from development: 366 Visual SourceSafe files (`vssver.scc`), 135 texture
converter scripts (`.TSC`) with their logs (`.STF`), and the text and binary lists beside each level pack. That the game
never reads them is an inference. None was read in the two runs below.

## Levels

Level packs are in `LevelData_LVL/Course/CrsNN/DIFFICULTY/MODE`. `NN` is 00 to 06, and the difficulty is `Normal`, `Hard`,
`Expert` or `Diamond`. Not every course has every difficulty: 00 has only Normal and Diamond, and 06 has no Hard.

The pack in the difficulty folder itself is loaded together with one pack for the mode (`Match`, `Gate`, `Time`,
`Stunt`, and in some places `2P` and `MP`) and one from `World` for the number of players (`1P`, `2P` or `MP`). That
combination was seen for one race only; for the others it is an inference from the names. `Common.LVL`, `1P.LVL`,
`2P.LVL` and `MP.LVL` are shared by all courses.

## What loads when

From the headless runner with `GAME_LOG_DISC=1`, matching each read with the file table. The first run used no
buttons for 12.3 guest seconds; the second used the race presses in [startup.md](startup.md) for 55.6 seconds.

| Step | Files, in order |
| --- | --- |
| Startup | `objs/objInfo.dat`, transition textures, start of `sound/snddata.obj`, `fade/*`, `UI/ui.*`, `UI/countDown.*`, `UI/ui3d.*`, `Misc/logo.*`, `NST_presents.tpl` |
| Intro movie | **`e3movie.thp`**, with parts of `snddata.obj` before it |
| Front end | `UI/NodeFile_ui3d.*`, `UI/bgFrontEnd1.*`, `UI/uiAEKey.bin`, `UI/ui3dcam.bin`, `UI/tip_arrows.*`, a streamed track |
| Memory card screen | `MEMCARD/memcard_layoutdata_english.dat`, `memcard_english.tpl`, `gamesave.tpl` |
| Loading screen | more of `snddata.obj` (5.6 MB), `loadScr/matchload/*` for the course and the rival, `loadScr/mp3.*` |
| Level | `Crs04_00.LVL`, `Common.LVL`, `Crs04_00_M.LVL`, `Crs04_00_1P.LVL`, `1P.LVL` |
| Riders | `Player/player0/*`, `Player/boards/board00.tpl`, `Player/player4/*`, `board12.tpl`, snow textures |
| Race screens | `UI/resultsmatch.*`, `UI/pause.*`, tips, `UI/prerace_novice.*`, a streamed track, `sound/voicelist.dat` |

- The first race of the novice challenge is on course 04, Normal.
- The intro movie is `e3movie.thp`, not `choke-video.thp`. It lasts 132.0 seconds, which matches the 132.2 seconds
  that state 6 took in [startup.md](startup.md). `choke-video.thp` lasts 242.0 seconds and was not read.
- The only file read from `objs` was `objInfo.dat`. The objects of a race come from the level packs, which hold files
  with the same extensions, so the other files in `objs` may be unused (inference).

## Formats

All numbers are big-endian.

| Extension | Files | Format |
| --- | --- | --- |
| `.LVL` | 177 | Level pack, see below |
| `.tpl` | 787 | Nintendo's texture palette, magic `0x0020AF30` |
| `.thp` | 16 | Nintendo's movie format, version 1.1 |
| `.adp` | 78 | Streamed stereo ADPCM, played by the disc drive |
| `snddata.obj` | 1 | Sound bank, see below |
| `.geo` | 669 | Models. The word at `0x18` is the file size (checked). The word at 4 is `0x2011` in 634 files and `0x2009` in 35. |
| `.OBJ` (`NodeFile_*`) | 1, and 73 in packs | Scene nodes (inference from the name) |
| `.col` | 180 | Collision data (inference from the name) |
| `.mtl` | 339 | Materials (inference from the name). All but three start with the offset `0x80`. |
| `.lig` | 7, and 86 in packs | Lights (inference from the name) |
| `.scb` | 283 | State scripts, see below |
| `.ani` | 142 | Animation. A 16-bit frame count, two type bytes, then frames of equal size (sizes checked). |
| `*AEKey.bin` | 16 | A count, then that many rising offsets (checked): keyframes for menu animation (inference) |
| `boarddata/*.dat` | 13 | Text with `//` comments. The `_AI` files hold separate values for computer riders (inference). |

### Level pack (`.LVL`)

A plain, uncompressed container. This was checked for all 177 packs.

| Offset | Meaning |
| --- | --- |
| `0x00` | Number of entries, n |
| `0x04` | n + 1 offsets from the start of the file. The last one is the file size. |
| next multiple of 32 | The entries, each padded to 32 bytes |

The last entry is a table of names, identical to the `*_CONTENTS.bin` file beside the pack. It has 36 bytes per row: a
32-byte name and a 32-bit value. The first two rows are settings (`CONTENTS_FLAG` = 2, `NAME_LEN_MAX` = 32); each
following row gives the name and the unpadded size of one entry, in order. Names end at the first zero byte, and the bytes after it
are leftovers.

Together the packs hold 820 `.BIN`, 265 `.TPL`, 227 `.GEO`, 121 `.MTL`, 86 `.LIG`, 73 `.OBJ`, 63 `.COL` and 25 `.DAT`
entries.

### Textures (`.tpl`)

The 787 files hold 9,751 images, none larger than 1,024 pixels on a side.

| GX format | Images |
| --- | --- |
| CMPR | 6,191 |
| I4 | 1,613 |
| IA4 | 560 |
| RGB5A3 | 391 |
| IA8 | 363 |
| RGBA8 | 259 |
| I8 | 229 |
| RGB565 | 138 |
| C8 (with a palette) | 7 |

### Movies (`.thp`)

| File | Picture | Length | Sound |
| --- | --- | --- | --- |
| `e3movie.thp` | 640x480 | 3,955 frames, 132.0 s | stereo, 32,000 Hz |
| `choke-video.thp` | 640x480 | 7,254 frames, 242.0 s | stereo, 32,000 Hz |
| `Misc/THP/*.thp` (14) | 208x480 | 33 to 60 frames | none |

All run at 29.97 frames per second.

### Music (`.adp`)

32-byte blocks with 28 stereo samples each; the first two bytes are repeated in the next two (checked in the first
64 KB of each file). Every file is a multiple of 32 KB. At the drive's 48,000 Hz they play for 118 minutes in total.

### Sound bank (`snddata.obj`)

| Offset | Meaning |
| --- | --- |
| `0x00` | `SNDFILE` and a zero byte |
| `0x08` | Number of entries, 142 |
| `0x0C` | File size |
| `0x20` | Entries of 64 bytes: a 32-byte name, offset, size, zeros |

The entries are 47 `.dat`, 29 `.mtl`, 27 `.stk`, 16 `.ssl`, 15 `.rvb` and 8 `.stl`. Samples are
probably in `.dat` and reverb settings in `.rvb` (inference from the names). The game reads the bank in pieces, not as a whole.

### State scripts (`.scb`)

A 16-bit version, a 16-bit number of states, 12 more bytes, and then 36 bytes per state: a 32-byte name and the offset
of its data. 278 files have version 8. Avalanches, for example, go through `PreRace`, `Hold` and `Fall`. Three of the
files in `script/` use another layout.

### Tables

| File | Layout |
| --- | --- |
| `objs/objInfo.dat` | Header with counts, offsets and record sizes: 295 records of 364 bytes at `0x40`, then 65 records of 132 bytes. The records start with an object name. |
| `Tricks/tricks.bin` | A count (29), then records of 64 bytes that start with a name |

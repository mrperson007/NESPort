# Wide-screen and sprite-limit tests

    cd nesport/tests/wide && python3 run.py

That one command compiles the source tree this folder sits in (Linux build of the same generated C and runtime), plays every
program with both options off, with `NESPORT_WIDE=85` and `64`, and the sprite programs also with `NESPORT_NOLIMIT=1`, and checks
every third picture. The exit code is 0 only when nothing is wrong. On two busy cores it takes about 10 to 15 minutes, so run it in the
background or name a few programs: `python3 run.py h_vert blocks`.

Needs: Go, gcc, Python with numpy and Pillow; `cynes` for the reference check; retrodisasm (`bash scripts/build-tools.sh linux` puts it in `build/linux/tools`, or
set `RETRODISASM`). ca65/ld65 only to rebuild the programs (`python3 gen.py`).

| option | meaning |
|---|---|
| `-m 85,64,88` | margins to try |
| `-s 1` | check every picture instead of every third |
| `-v` | one line per picture |
| `-o DIR` | where builds and failure pictures go (default `/tmp/widetest`) |
| `--tree DIR` | test another source tree |
| `--keep` | don't rebuild what is already in that folder (never after changing the source!) |
| `--off-only` | only compare the ordinary picture with cynes |
| `--exe PATH/nesport-cli.exe` | also build the real Windows program, run it through wine at three frames, and require the same picture |
| `--full` | let the builder do its long automatic test runs |


## Verdicts
Each 8x8 cell of the margins is compared with the level the program really has (`world.py`), in the colours on screen at that moment.
- **correct** the real level. **neutral** the backdrop colour, always allowed. **partial** some of each.
- **WRONG** anything else, and anything but backdrop outside the level. *palette only*: right pattern, wrong colours. *black*: plain black where the backdrop isn't.
- **status bar** pixels beside a fixed bar that are not backdrop, black, or the bar's own edge colour carried on.
- **middle** pixels of the ordinary 256 columns that changed into something wrong. A left column the game hides may be filled in, and wrong colours at the seam may be put right (counted separately).
- The last figure is how much of what the player had already seen is filled in. All-neutral margins are not wrong, so this is reported separately, under "worth a look".

Lines where a split happens (26-33 in `h_bar`, 189-194 in `blocks`) are not judged in the margins.
In the sprite programs "MASK DEFEATED" means that 4 sprites the game hides on purpose behind 8 blank ones became visible.

Failure pictures: expected on top, actual in the middle, wrong pixels in red at the bottom.

## Programs
Each starts with a "title screen" of junk that stays in video memory wherever the level isn't loaded. That title is not judged.
| name | what it catches |
|---|---|
| h_vert | junk beyond the 4 columns loaded ahead, both ends of the level, scrolling back |
| h_bar | the same with a fixed bar (sprite 0); junk sits beside the bar in video memory |
| h_change | another level loaded with the screen off, once at the very same scroll position: old columns must be forgotten |
| h_mask | left column hidden |
| h_hmir | horizontal mirroring, left column hidden: only memory can fill the margins; the wrap-round colour glitch at the edge must not be remembered |
| v_scroll | nothing exists at the sides: must stay neutral |
| v_wide | vertical scrolling, real columns at both sides |
| blocks | MMC3, bar from line 192 by interrupt, level in cartridge RAM in the SMB3 layout, both directions, graphics that swap every 16 frames, two tile sets, level changes |
| blocks_decoy | the same picture, but $6000 holds a different level, so it must not be believed |
| sprites, sprites16 | 12 on a line, two kinds of deliberate mask, sprites over the right edge (one of them the 10th on its line), and what a game can notice (sprite 0, overflow, $2004) shown as numbers that must not change |

`python3 selftest.py DIR` (after `run.py --off-only -o DIR`) checks the checker with good and deliberately bad margins.
`python3 check.py PROGRAM BASE.ppm WIDE.ppm FRAME` judges two saved `--explore` pictures. FRAME is the frame number given to `--explore`.

## Things beside the screen
`python3 things.py -b` builds `blocks_things`, a program with walking things kept the way SMB3 keeps its enemies, and checks on every frame that each is drawn
beside the screen exactly where the program has it, that nothing else is there, and that each wakes before its place comes into view.
`stripes.py blocks_blank` does the same for the stripe above a status bar (after `run.py blocks_blank`).
`ends.py -b` checks what is shown beyond the first and last column of a level (`blocks_ends`).

## Games without a plug-in
`tests/games/auto_tour.sh [-m 64] [GAME ...]` plays each translated game with `NESPORT_NOPLUG=1` (no plug-ins) and prints judge.py's numbers: what `runtime/wide_auto.c`
finds out by itself. `NESPORT_NOAUTO=1` turns that part off for comparison, `EXTRA=-DAU_TRACE` prints what it tries. Both variables are for tests only. A game must do exactly the same with
the wide picture on and off: compare two RAMLOG files.

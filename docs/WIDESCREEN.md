# How widescreen works

The NES draws 256 pixels across. A 16:9 picture at the same height needs 85 more on each side. NESPort fills them in four ways, best first.

1. **A plug-in for the game** (`runtime/wide_<name>.c`) reads the level from the game's own data, so the sides are right from the first frame.
2. **Trying things out** (`runtime/wide_auto.c`). For other games, a hidden copy of the machine runs ahead with the camera pushed aside, and what it draws is used.
3. **Memory** (`runtime/wide.c`). Whatever is still in video memory, or was seen before, is shown.
4. **Plain continuation.** Beyond the end of a level, floors and walls carry on if they are regular. Otherwise the side gets the background colour.

The rule everywhere: if something can't be proved right, show less.

**Enemies.** The game stores screen positions in 8 bits, so it can't draw beside the screen. Its own drawing routine is therefore run on a throwaway copy of the machine with the camera moved, once for each side, and the sprites from there are added.

## Add a game

The interface is described at the top of [`runtime/wide_games.c`](../runtime/wide_games.c); `wide_smb3.c` is the most complete example. You write some of these:

| Function | Job |
|---|---|
| `find` | Recognise the game by short pieces of its own code. Never use its name or a checksum. |
| `ready` | Once a frame: can the level be read, and does it match the screen? |
| `origin`, `cell` | Where the camera is in the level, and which pattern stands at a place. |
| `before` | Move the distance at which enemies wake up. |
| `copy` | Push the camera aside and call the game's drawing routines. |
| `line` | Repair lines that aren't level, such as a status bar. |

Then add the file to the list in `wide_games.c` and the one in `fuzz_test.go`.

**Check it.** `tests/games/` has a scripted player (`play.c`), a judge that compares the sides with what the middle of the screen later showed there (`judge.py`), and a tour script per game. Look at the pictures too; numbers miss ugly things.

**Don't commit game data.** Only the short byte patterns needed to recognise code belong in the source.

## Environment variables for testing

| Variable | Meaning |
|---|---|
| `NESPORT_WIDE=85` or `64` | 16:9 or 16:10 |
| `NESPORT_NOSLOW=1`, `NESPORT_NOLIMIT=1` | extra time per frame, no sprite limit |
| `NESPORT_NOPLUG=1` | automatic mode only |
| `NESPORT_NOAUTO=1` | no automatic mode |

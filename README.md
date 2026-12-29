# NESPort

Turns NES games into standalone Windows programs, with real widescreen.

NESPort translates a game's 6502 code to C ahead of time, compiles it to x64 machine code and links it with a small native library that does the work of the console's graphics and sound chips. You get one `.exe` that needs no ROM and no emulator, plus the C source and a labelled disassembly.

![The included demo game at 4:3 and at 16:9](docs/widescreen.png)

*The demo game in this repository, as the NES shows it and in widescreen. Nothing in the game was changed.*

## What it does

- **Widescreen, 16:10 or 16:9.** The sides show the actual level, not a stretched picture. Eleven games have support of their own, which also makes enemies wake at the wide edge. Other scrolling games are handled automatically.
- **No slowdown.** When a game has more to do than an NES could manage in one frame, it gets the time.
- **No sprite limit** (optional), so no flicker in busy scenes.
- **Save states, gamepads, fullscreen, battery saves.**
- **Source you can change.** Edit the C in `source\` or give variables names in `names.txt` and build again.

## Use it

1. Download `NESPort-windows.zip` from the Releases page, or build it (below), and unzip it.
2. Open `NESPort.exe` and choose a `.nes` file. No game at hand? Use [`demo/demo.nes`](demo/demo.nes).
3. Press **Play it**. Most games take under a minute.

Widescreen is in the game's **View** menu; the rest is under **Options**. Keys: arrows, X = A, Z = B, Enter = Start, right Shift = Select, F5/F9 = save/load state, F11 = fullscreen. More in [`dist/README.txt`](dist/README.txt).

**No games are included, and please don't ask for any.** Use games you have the right to use. A program made by NESPort contains the original game's code and graphics, so don't share it unless the game is yours to share.

## Which games work

Cartridge types (mappers) 0-5, 7, 9-11, 13, 21-26, 28, 34, 66, 69, 71, 79, 87, 118, 119, 180, 185, 206 and 232. Some of these have only been tested with small test programs; the list is in `dist/README.txt`.

Widescreen made for the game: Super Mario Bros. 1, 2 and 3, DuckTales, Yo! Noid, Castlevania, Contra, Mega Man 2, Metroid, The Legend of Zelda, Rad Racer.

### Known limits

- Tested mostly by scripts that play far into the games, not by people finishing them. Expect bugs.
- Games have room for only a few enemies at once, so some still appear late in widescreen.
- Automatic widescreen fills the sides a moment after a level starts. Games that never scroll get plain borders.
- The C is a faithful machine translation. It is not the tidy source a hand-made decompilation gives you.

## How it works

1. `analyze.go`, `lift.go`: find the code by following every jump from the entry points, including jump tables and bank switches.
2. `emit.go`, `output.go`: write it as C. Every instruction keeps its cycle count, because games depend on timing.
3. The program plays itself without a window. Code it reaches that the analysis missed is added, and it is built again.
4. The bundled Tiny C Compiler makes the `.exe` from that and the library in [`runtime/`](runtime).

There is no general 6502 interpreter in the result. Bytes that *might* be code are translated too, as a safety net, and routines a game writes into RAM are translated ahead of time and checked before they run.

Widescreen is explained in [`docs/WIDESCREEN.md`](docs/WIDESCREEN.md), including how to add a game.

## Build it

On Linux or WSL, with Go 1.26 or newer, `gcc`, `git`, `zip` and `x86_64-w64-mingw32-gcc` (Debian/Ubuntu: `gcc-mingw-w64-x86-64`):

```
bash scripts/build.sh            # build/NESPort-windows.zip
bash scripts/build.sh linux      # a Linux build for development; the games it makes run without a window, for testing
go test .                   # the main tests
```

The script downloads retrodisasm and Tiny C Compiler at fixed versions and builds them from source. More tests are described in [`tests/wide/RUN.md`](tests/wide/RUN.md).

## Credits

- [retrodisasm](https://github.com/retroenv/retrodisasm) by retroenv (Apache 2.0) makes the disassembly.
- [Tiny C Compiler](https://github.com/TinyCC/tinycc) (LGPL 2.1) compiles the games.
- The [NESdev Wiki](https://www.nesdev.org/wiki/) is where the hardware's behaviour is documented.
- Much of the code was written with Claude, Anthropic's AI model.

NESPort is under the [MIT licence](LICENSE). It is not affiliated with Nintendo or any game's publisher; game names are used only to say what works.

NESPort - turns NES games into Windows programs

HOW TO USE
  1. Unzip the whole folder somewhere (keep "tools" next to NESPort.exe).
  2. Open NESPort.exe and choose a .nes file (or a .zip holding one), or drag it onto the window.
  3. Press "Play it".
  Small games take well under a minute; big ones can take several.

WHAT YOU GET (in a folder next to the ROM)
  <Game>.exe     The game as a standalone 64-bit Windows program. It doesn't need the ROM.
  source\game.c  The game's code, translated to C.
  source\vars.h  Its variables and data tables.
  source\spare.c Translations of places that might be code, as a safety net.
  game.asm       Labeled 6502 assembly from retrodisasm (missing if it doesn't support the cartridge).
  names.txt      Put your own names here (0021 player_x) and build again.
  found.txt      Code locations the automatic test runs discovered.

CONTROLS (change them in the Options menu)
  Arrows = D-pad   X = A   Z = B   Enter = Start   Right Shift = Select
  F5 / F9 save and load state   P pause   F2 reset   F11 full screen
  Xbox-style gamepads work, one per player.
  Saves go next to the game, or to %APPDATA%\NESPort if that folder is read-only.

EXTRAS (in the game's menus; the first two are off until you turn them on)
  Options > No sprite limit   Draws every sprite. The NES only draws 8 on a line, which makes busy
                              scenes flicker. A game that hides things with the limit in an unusual
                              way may show something it meant to hide.
  View > Widescreen           16:10 or 16:9. The sides show the level, and enemies where that is possible.
                              Super Mario Bros. 1, 2 and 3, DuckTales, Yo! Noid, Castlevania, Contra,
                              Mega Man 2, Metroid, The Legend of Zelda and Rad Racer have support of their own:
                              levels are filled from the start, go on beyond their ends, and enemies wake
                              at the edge of the wide picture. That changes play a little: they start
                              moving sooner, and when a game has no room for more enemies one may appear
                              late. In all other games NESPort finds out for itself, by letting a hidden
                              copy of the game run ahead. The sides then fill a moment after a level starts,
                              and enemies wake where they always did. Games that never scroll keep plain
                              borders. Zelda shows the neighbouring screens (in dungeons only rooms you
                              have been in).
  Options > No slowdown        On from the start. An NES skipped pictures when a lot was going on, and the
                              game ran at half speed. Now it gets the time it needs. Switch it off for the
                              original's slowdown, or if a game misbehaves.
  Options > Hide stray lines  On from the start. Some games switch the picture off for a line or two
                              above a status bar, which a real NES shows as a stripe. This covers it.

HOW IT WORKS, HONESTLY
  The game's 6502 code becomes C, then real x64 machine code. There is no ROM file to load and no
  general 6502 interpreter in the .exe. The NES's graphics, sound and cartridge chips don't exist in
  a PC, so a native library included in each .exe does their jobs. Routines that a game writes into
  memory while running are translated ahead of time and checked against memory before they run.

READING game.c
  A, X, Y        The 6502 registers.
  AT(addr, n)    This spot was at `addr`; n cycles pass; interrupts may run here.
  T(n)           n more cycles pass. PX adds one when a table read crosses a page.
  CALL(f, addr)  Call f, then continue at addr.
  JUMP(addr)     Go to code in another function.
  io_write(...)  Talk to the graphics or sound hardware.
  carry, zr, ng  Flags, kept only where later code may use them.
  WROTE, LATE_I  Fine timing for sound samples and interrupts.

COMMAND LINE
  nesport-cli.exe [-o folder] [-title name] [-fast] [-pal | -ntsc] [-mmc3a] game.nes
  -mmc3a uses the oldest revision of the MMC3 chip. Hardly any game needs it.

EUROPEAN (PAL) GAMES
  Files with (E) or (Europe) in the name use 50 Hz timing automatically. You can also pick the speed
  in the window.

SUPPORTED CARTRIDGES (mappers)
  0-5, 7, 9, 10, 11, 13, 21-26, 28, 34, 66, 69, 71, 79, 87, 118, 119, 180, 185, 206, 232
  Tested only with small programs written for the purpose, not real games:
  9, 10, 13, 21, 23-26, 69, 79, 87, 118, 119, 180, 185, 232

IF A GAME STOPS WITH A MESSAGE
  It reached code that no test run had seen. The spot is recorded automatically,
  so build the game again and it will be included.

IF A GAME GOES WRONG DURING ITS TEST RUN
  The window says so, and a trace.txt file appears in the output folder. It lists the last jumps and
  register values (no game content), which is what's needed to find the bug.

IF SOMETHING LOOKS WRONG WHILE PLAYING
  Press F8 right after it happens (or Options > Save bug report). "<Game> bug.txt" appears next to the
  game: the last two seconds of pictures and what the game told the video hardware. It contains
  screenshots and memory values, but not the game's code or graphics files.

CREDITS
  Disassembly: retrodisasm by retroenv (Apache 2.0), github.com/retroenv/retrodisasm
  Compiler: Tiny C Compiler (LGPL 2.1), github.com/TinyCC/tinycc
  License texts are in the licenses folder.
  Only convert games you have the right to use.

# Contributing

Bug reports and pull requests are welcome.

**Reporting a bug.** Press F8 in the game right after it happens and describe what you saw. The report file contains screenshots and memory contents of the game, so look at it before you post it publicly. Say which game and version it is, but never attach a ROM or a program made from one.

**Pull requests**

- No ROMs, game graphics, level data or save states. `.gitignore` blocks most of them; please check anyway.
- `gofmt`, `go vet .` and `go test .` must pass.
- The code in `runtime/` has to compile with Tiny C Compiler: plain C99, no compiler extensions.
- With widescreen off, the picture must stay exactly the same.

package main

import (
	"context"
	"flag"
	"fmt"
	"os"
	"os/signal"
	"strings"
)

func main() {
	if len(os.Args) == 1 || windowed() && !strings.HasPrefix(os.Args[1], "-") {
		gui()
		return
	}
	o := Options{Log: func(s string) { fmt.Println(s) }}
	flag.StringVar(&o.Out, "o", "", "output folder (default: next to the ROM)")
	flag.StringVar(&o.Title, "title", "", "game title, used for the window and the .exe name")
	flag.BoolVar(&o.NoExplore, "fast", false, "skip the automatic test runs that look for missed code")
	flag.BoolVar(&o.Pal, "pal", false, "use European (PAL) timing")
	flag.BoolVar(&o.Ntsc, "ntsc", false, "use American/Japanese (NTSC) timing")
	flag.BoolVar(&o.Mmc3a, "mmc3a", false, "MMC3 games: behave like the oldest version of that chip, which raises fewer interrupts")
	flag.Parse()
	if o.Pal && o.Ntsc {
		fmt.Println("choose -pal or -ntsc, not both")
		os.Exit(2)
	}
	if flag.NArg() != 1 {
		fmt.Println("usage: nesport [-o folder] [-title name] [-fast] [-pal | -ntsc] [-mmc3a] game.nes")
		os.Exit(2)
	}
	o.Rom = flag.Arg(0)
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
	defer stop()
	o.Ctx = ctx
	if _, err := build(o); err != nil {
		if err == errStopped {
			fmt.Fprintln(os.Stderr, "Stopped.")
		} else {
			fmt.Fprintln(os.Stderr, "Error:", err)
		}
		os.Exit(1)
	}
}

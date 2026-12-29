//go:build !windows

package main

import "os/exec"

func hideWindow(c *exec.Cmd) {}
func windowed() bool         { return false }
func gui()                   {}

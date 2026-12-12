//go:build !windows

package main

import (
	"fmt"
	"os"
	"os/exec"
	"strings"
)

func hide(cmd *exec.Cmd) {}

func browsers() []string {
	out := []string{}
	for _, n := range []string{"microsoft-edge", "google-chrome", "google-chrome-stable", "chromium", "chromium-browser"} {
		if p, err := exec.LookPath(n); err == nil {
			out = append(out, p)
		}
	}
	return out
}

func openDefault(url string) { exec.Command("xdg-open", url).Start() }

func pickFolder() (string, error) {
	if p, err := exec.LookPath("zenity"); err == nil {
		b, err := exec.Command(p, "--file-selection", "--directory").Output()
		if err != nil {
			return "", nil
		}
		return strings.TrimSpace(string(b)), nil
	}
	if p := os.Getenv("XS_PICK"); p != "" { // tests
		return p, nil
	}
	return "", fmt.Errorf("no folder dialog available (install zenity)")
}

func message(title, text string) { fmt.Fprintln(os.Stderr, title+": "+text) }

//go:build windows

package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"unsafe"
)

func hide(cmd *exec.Cmd) { cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: 0x08000000} }

func browsers() []string {
	var out []string
	for _, env := range []string{"ProgramFiles(x86)", "ProgramFiles", "ProgramW6432", "LOCALAPPDATA"} {
		d := os.Getenv(env)
		if d == "" {
			continue
		}
		out = append(out, filepath.Join(d, `Microsoft\Edge\Application\msedge.exe`))
	}
	for _, env := range []string{"ProgramFiles(x86)", "ProgramFiles", "ProgramW6432", "LOCALAPPDATA"} {
		d := os.Getenv(env)
		if d == "" {
			continue
		}
		out = append(out, filepath.Join(d, `Google\Chrome\Application\chrome.exe`))
	}
	return out
}

func openDefault(url string) {
	cmd := exec.Command("rundll32", "url.dll,FileProtocolHandler", url)
	hide(cmd)
	cmd.Start()
}

const psPick = `Add-Type -AssemblyName System.Windows.Forms
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$owner = New-Object System.Windows.Forms.Form -Property @{TopMost = $true; ShowInTaskbar = $false; WindowState = 'Minimized'}
$f = New-Object System.Windows.Forms.FolderBrowserDialog
$f.Description = 'xmod Studio - choose a folder'
$f.ShowNewFolderButton = $true
if ($f.ShowDialog($owner) -eq [System.Windows.Forms.DialogResult]::OK) { Write-Output $f.SelectedPath }`

func pickFolder() (string, error) {
	cmd := exec.Command("powershell", "-NoProfile", "-NonInteractive", "-STA", "-ExecutionPolicy", "Bypass", "-Command", psPick)
	hide(cmd)
	b, err := cmd.Output()
	if err != nil {
		return "", err
	}
	return strings.TrimSpace(string(b)), nil
}

func message(title, text string) {
	u := syscall.NewLazyDLL("user32.dll").NewProc("MessageBoxW")
	t, _ := syscall.UTF16PtrFromString(title)
	m, _ := syscall.UTF16PtrFromString(text)
	u.Call(0, uintptr(unsafe.Pointer(m)), uintptr(unsafe.Pointer(t)), 0x10)
}

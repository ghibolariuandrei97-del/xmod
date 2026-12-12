// xmod Studio launcher: serves the editor (embedded web/) on 127.0.0.1 with a per-run token,
// gives it a small file API, and opens it in an Edge/Chrome app window. Closes itself when the window closes.
package main

import (
	"crypto/rand"
	"embed"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"sync"
	"time"
)

const version = "1.0.0"

//go:embed all:web
var webFS embed.FS

var (
	token    string
	addr     string
	lastPing time.Time
	pingMu   sync.Mutex
)

func main() {
	logf := setupLog()
	defer logf.Close()

	b := make([]byte, 16)
	rand.Read(b)
	token = hex.EncodeToString(b)

	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		fatal("Cannot open a local port: " + err.Error())
	}
	addr = ln.Addr().String()

	// web files: a "web" folder next to the exe wins (for development), otherwise the embedded copy
	var root http.FileSystem
	if exe, err := os.Executable(); err == nil {
		dir := filepath.Join(filepath.Dir(exe), "web")
		if st, err := os.Stat(filepath.Join(dir, "index.html")); err == nil && !st.IsDir() {
			root = http.Dir(dir)
			log.Println("serving web from", dir)
		}
	}
	if root == nil {
		sub, _ := fs.Sub(webFS, "web")
		root = http.FS(sub)
	}

	mux := http.NewServeMux()
	files := http.FileServer(root)
	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		if !hostOK(r) {
			http.Error(w, "forbidden", 403)
			return
		}
		w.Header().Set("Cache-Control", "no-cache")
		w.Header().Set("X-Content-Type-Options", "nosniff")
		if strings.HasSuffix(r.URL.Path, ".wasm") {
			w.Header().Set("Content-Type", "application/wasm")
		}
		files.ServeHTTP(w, r)
	})
	api(mux)

	url := fmt.Sprintf("http://%s/index.html?t=%s", addr, token)
	log.Println("xmod Studio", version, "at", url)
	srv := &http.Server{Handler: mux, ReadHeaderTimeout: 10 * time.Second}
	go srv.Serve(ln)

	if os.Getenv("XS_NO_BROWSER") != "" {
		fmt.Println(url)
		select {}
	}
	done := openWindow(url)
	pingMu.Lock()
	lastPing = time.Now()
	pingMu.Unlock()
	// exit when the app window is closed (own browser process), or when the page stops pinging
	tick := time.NewTicker(5 * time.Second)
	for {
		select {
		case <-done:
			log.Println("window closed")
			time.Sleep(300 * time.Millisecond)
			if !recentPing(4 * time.Second) {
				return
			}
			done = nil // the browser handed the window to an existing instance: rely on pings
		case <-tick.C:
			if !recentPing(45 * time.Second) {
				log.Println("no ping, exiting")
				return
			}
		}
	}
}

func recentPing(d time.Duration) bool {
	pingMu.Lock()
	defer pingMu.Unlock()
	return time.Since(lastPing) < d
}

// only our own origin: blocks DNS-rebinding pages from talking to the API
func hostOK(r *http.Request) bool { return r.Host == addr }

func setupLog() *os.File {
	dir := appDataDir()
	os.MkdirAll(dir, 0o755)
	f, err := os.OpenFile(filepath.Join(dir, "xmod-studio.log"), os.O_CREATE|os.O_WRONLY|os.O_TRUNC, 0o644)
	if err != nil {
		return os.Stderr
	}
	log.SetOutput(io.MultiWriter(f, os.Stderr))
	return f
}

func appDataDir() string {
	if runtime.GOOS == "windows" {
		if d := os.Getenv("LOCALAPPDATA"); d != "" {
			return filepath.Join(d, "xmod Studio")
		}
	}
	d, _ := os.UserConfigDir()
	if d == "" {
		d = os.TempDir()
	}
	return filepath.Join(d, "xmod-studio")
}

func homeProjects() string {
	h, _ := os.UserHomeDir()
	docs := filepath.Join(h, "Documents")
	if st, err := os.Stat(docs); err != nil || !st.IsDir() {
		docs = h
	}
	p := filepath.Join(docs, "xmod Studio", "projects")
	os.MkdirAll(p, 0o755)
	return p
}

// ------------------------------------------------------------------ file API
func toOS(p string) string { return filepath.Clean(filepath.FromSlash(p)) }
func toWeb(p string) string { return filepath.ToSlash(p) }

func jsonOut(w http.ResponseWriter, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	json.NewEncoder(w).Encode(v)
}

type entry struct {
	Name string `json:"name"`
	Dir  bool   `json:"dir"`
	Size int64  `json:"size"`
}

type fileText struct {
	Path string `json:"path"`
	Text string `json:"text"`
}

func api(mux *http.ServeMux) {
	h := func(path string, method string, fn func(w http.ResponseWriter, r *http.Request) error) {
		mux.HandleFunc("/api/"+path, func(w http.ResponseWriter, r *http.Request) {
			if !hostOK(r) || r.Header.Get("X-Token") != token {
				http.Error(w, "forbidden", 403)
				return
			}
			if method != "" && r.Method != method {
				http.Error(w, "method", 405)
				return
			}
			if err := fn(w, r); err != nil {
				http.Error(w, err.Error(), 400)
			}
		})
	}
	q := func(r *http.Request, k string) string { return r.URL.Query().Get(k) }

	h("ping", "", func(w http.ResponseWriter, r *http.Request) error {
		pingMu.Lock()
		lastPing = time.Now()
		pingMu.Unlock()
		jsonOut(w, map[string]bool{"ok": true})
		return nil
	})
	h("info", "", func(w http.ResponseWriter, r *http.Request) error {
		home := homeProjects()
		jsonOut(w, map[string]string{"mode": "local", "home": toWeb(home), "docs": toWeb(filepath.Dir(home)), "version": version, "os": runtime.GOOS})
		return nil
	})
	h("list", "", func(w http.ResponseWriter, r *http.Request) error {
		des, err := os.ReadDir(toOS(q(r, "path")))
		if err != nil {
			return err
		}
		out := []entry{}
		for _, d := range des {
			e := entry{Name: d.Name(), Dir: d.IsDir()}
			if info, err := d.Info(); err == nil && !d.IsDir() {
				e.Size = info.Size()
			}
			out = append(out, e)
		}
		jsonOut(w, out)
		return nil
	})
	h("read", "", func(w http.ResponseWriter, r *http.Request) error {
		p := toOS(q(r, "path"))
		st, err := os.Stat(p)
		if err != nil {
			return err
		}
		if st.Size() > 8<<20 {
			return fmt.Errorf("file too big (%d MB)", st.Size()>>20)
		}
		b, err := os.ReadFile(p)
		if err != nil {
			return err
		}
		w.Header().Set("Content-Type", "text/plain; charset=utf-8")
		w.Write(stripBOM(b))
		return nil
	})
	h("write", "POST", func(w http.ResponseWriter, r *http.Request) error {
		p := toOS(q(r, "path"))
		b, err := io.ReadAll(io.LimitReader(r.Body, 16<<20))
		if err != nil {
			return err
		}
		if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
			return err
		}
		// write to a temp file, then replace: a crash never leaves half a plugin
		tmp := p + ".xs-tmp"
		if err := os.WriteFile(tmp, b, 0o644); err != nil {
			return err
		}
		if err := os.Rename(tmp, p); err != nil {
			os.Remove(tmp)
			if err2 := os.WriteFile(p, b, 0o644); err2 != nil {
				return err2
			}
		}
		jsonOut(w, map[string]bool{"ok": true})
		return nil
	})
	h("mkdir", "POST", func(w http.ResponseWriter, r *http.Request) error {
		if err := os.MkdirAll(toOS(q(r, "path")), 0o755); err != nil {
			return err
		}
		jsonOut(w, map[string]bool{"ok": true})
		return nil
	})
	h("remove", "POST", func(w http.ResponseWriter, r *http.Request) error {
		p := toOS(q(r, "path"))
		if len(p) < 4 || p == filepath.VolumeName(p)+string(filepath.Separator) {
			return fmt.Errorf("refusing to remove %s", p)
		}
		if err := os.RemoveAll(p); err != nil {
			return err
		}
		jsonOut(w, map[string]bool{"ok": true})
		return nil
	})
	h("rename", "POST", func(w http.ResponseWriter, r *http.Request) error {
		to := toOS(q(r, "to"))
		if _, err := os.Stat(to); err == nil {
			return fmt.Errorf("%s already exists", filepath.Base(to))
		}
		if err := os.Rename(toOS(q(r, "from")), to); err != nil {
			return err
		}
		jsonOut(w, map[string]bool{"ok": true})
		return nil
	})
	h("exists", "", func(w http.ResponseWriter, r *http.Request) error {
		_, err := os.Stat(toOS(q(r, "path")))
		jsonOut(w, map[string]bool{"exists": err == nil})
		return nil
	})
	h("pick", "POST", func(w http.ResponseWriter, r *http.Request) error {
		p, err := pickFolder()
		if err != nil {
			return err
		}
		if p != "" {
			p = toWeb(p)
		}
		jsonOut(w, map[string]string{"path": p})
		return nil
	})
	h("walk", "", func(w http.ResponseWriter, r *http.Request) error {
		base := toOS(q(r, "path"))
		exts := []string{}
		for _, e := range strings.Split(q(r, "ext"), ",") {
			if e = strings.TrimSpace(strings.ToLower(e)); e != "" {
				exts = append(exts, e)
			}
		}
		out := []fileText{}
		total := 0
		err := filepath.WalkDir(base, func(p string, d fs.DirEntry, err error) error {
			if err != nil {
				return nil
			}
			name := d.Name()
			if d.IsDir() {
				if p != base && (strings.HasPrefix(name, ".") || name == "node_modules" || name == "logs" || name == "vaults") {
					return filepath.SkipDir
				}
				return nil
			}
			if len(out) >= 3000 || total > 64<<20 {
				return filepath.SkipAll
			}
			ext := strings.ToLower(filepath.Ext(name))
			ok := len(exts) == 0
			for _, e := range exts {
				if e == ext {
					ok = true
				}
			}
			if !ok {
				return nil
			}
			info, err := d.Info()
			if err != nil || info.Size() > 2<<20 {
				return nil
			}
			b, err := os.ReadFile(p)
			if err != nil {
				return nil
			}
			total += len(b)
			out = append(out, fileText{Path: toWeb(p), Text: string(stripBOM(b))})
			return nil
		})
		if err != nil {
			return err
		}
		sort.Slice(out, func(i, j int) bool { return out[i].Path < out[j].Path })
		jsonOut(w, out)
		return nil
	})
}

func stripBOM(b []byte) []byte {
	if len(b) >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF {
		return b[3:]
	}
	return b
}

// ------------------------------------------------------------------ browser window
func openWindow(url string) <-chan struct{} {
	done := make(chan struct{})
	profile := filepath.Join(appDataDir(), "browser")
	for _, b := range browsers() {
		if _, err := os.Stat(b); err != nil {
			continue
		}
		cmd := exec.Command(b, "--app="+url, "--user-data-dir="+profile, "--no-first-run", "--no-default-browser-check",
			"--disable-features=Translate,msEdgeSidebarV2,msHubApps", "--window-size=1366,800", "--disable-extensions")
		hide(cmd)
		if err := cmd.Start(); err != nil {
			log.Println("browser", b, err)
			continue
		}
		log.Println("opened", b)
		go func() { cmd.Wait(); close(done) }()
		return done
	}
	log.Println("no Edge/Chrome found, using the default browser")
	openDefault(url)
	return nil
}

func fatal(msg string) {
	log.Println(msg)
	message("xmod Studio", msg)
	os.Exit(1)
}

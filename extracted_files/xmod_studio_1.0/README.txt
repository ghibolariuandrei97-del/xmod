xmod Studio 1.0 - the plugin editor for xmod
=============================================

START
1. Unzip anywhere.
2. Double-click "xmod Studio.exe" (Windows 10/11, 32 or 64-bit).
   If Windows says "Windows protected your PC": "More info" -> "Run anyway" (the exe is not code-signed).
3. A window opens (it uses the Microsoft Edge that comes with Windows 10; nothing to install).
   Closing the window closes the program.

Works offline. Projects live in: Documents\xmod Studio\projects

FEATURES
- New (Ctrl+N): a plugin from 15 ready templates.
- TAB autocomplete for the whole xmod API, parameter hints, hover docs with examples.
- Live checking: real Lua 5.4 syntax check + xmod-aware checks (unknown functions with
  "did you mean", wrong event names, sandbox rules, precache outside precache...), underlined
  in red with a plain-words explanation and quick fixes.
- Check (F7): checks every file of the project.
- Test (F5): runs the plugin on a simulated server (de_dust2, 3 players, a kill, 2 minutes,
  every command) and reports errors with line numbers; "Simulated game" shows the chat.
- Library: every function and event of xmod, Nexus, NexusScript, Codex, ModCreator, Physics,
  query, the Lua libraries, Ham and ReAPI hooks, plus the full documentation with search.
- Project-wide search and replace, many tabs, dark/day themes, Romanian/English.
- Install: set your server folder in Settings; copies the plugin and enables it in plugins.ini.

SHORTCUTS: Ctrl+S save · Ctrl+N new · Ctrl+O open · F5 test · F7 check · Ctrl+Shift+F search
Log file: %LOCALAPPDATA%\xmod Studio\xmod-studio.log
Source code: the "source" folder (web/ = the editor, launcher/ = the Go launcher, build.sh).

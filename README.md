# Kook

Kook is a game trainer for Linux, in the spirit of Cheat Engine: it scans and
edits another process's memory from a small desktop window. It follows the
Omarchy theme and language, keeps a table of addresses you can freeze, and has
a hex view for looking at the bytes directly.

![Kook scanning a test process](docs/kook.png)

Kook is not a Cheat Engine port and does not run Windows code. A game running
under Wine or Proton is still a Linux process, so it can be attached to the
same way as a native one.

## What it does

- **Process picker.** Every process of your user, with a filter. Kook can also
  launch a program itself; anything it starts can be read without extra setup.
- **Scanning.** First scan for an exact value, or for an unknown value and
  narrow it down afterwards. The next scan can keep values that are exact,
  changed, unchanged, increased, decreased, increased by, or decreased by.
  Values are bytes, 2, 4 or 8 bytes, float, or double. Scan all readable
  memory, writable memory, writable private memory (the default), or loaded
  images; restrict to one module; scan at 1, 2, 4 or 8 byte alignment.
- **Results.** Address, current value, value at the previous scan, and type.
  Small result lists can refresh their values on demand; with direct access
  they refresh themselves while you watch.
- **Cheat table.** Keep addresses with a description and a value, toggle
  freezing per entry, and save or load tables as small JSON files. Freezing
  writes the value every 60 ms.
- **Memory view.** A hex dump of any readable address, 256, 1024 or 4096 bytes
  at a time, with a write box for patching bytes.
- **Keyboard first.** The shortcuts are in the window with `?` or F1.

The window follows the Omarchy palette live, light or dark, and the language
picked under Setup > Region > Language. Catalogs ship for English and
Simplified Chinese.

## Permission: why there is a helper

Linux does not let an ordinary process read another process's memory. The
kernel's Yama ptrace scope `1` (the usual Omarchy setting) allows a process to
read only its own descendants. Kook therefore has two ways in:

1. **A game Kook launches.** Use **Launch a program** in the window. The game
   becomes Kook's child (or grandchild), so the kernel allows the read. This
   needs no setup at all.
2. **A game already running.** Kook starts `kook-helper`, a small separate
   program with the single file capability `cap_sys_ptrace=ep`. The helper
   still runs as your user, refuses any process owned by another user, and
   talks to Kook over a one-shot, user-only Unix socket. The main window stays
   unprivileged.

Until the helper has its capability, the window shows **Limited access** and
its access dialog shows the exact command. Run it once:

```bash
sudo setcap cap_sys_ptrace=ep ~/.local/bin/kook-helper
```

or, from this repository:

```bash
scripts/enable-memory-access.sh ~/.local/bin/kook-helper
```

The app can also open a terminal with the command for you (**Set up access** >
**Run in a terminal**), then **Check again**. Capacities live on the file, so
run the command again after rebuilding or reinstalling the helper. You do not
need to change `ptrace_scope`, and no part of Kook runs as root.

Games protected by kernel-level anti-cheat, or that make themselves
unreadable, are out of reach. Do not use Kook online or where the game's rules
forbid it.

## Install

Kook is built against Qt 6. On Arch or Omarchy:

```bash
pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
bin/test
cmake --install build --prefix ~/.local
```

That installs `kook`, `kook-helper`, the launcher entry and the icon, so
Kook appears in the app launcher (Super + Space). Then give the installed
helper its capability once:

```bash
sudo setcap cap_sys_ptrace=ep ~/.local/bin/kook-helper
```

If you only run it from `build/`, set the capability on
`build/kook-helper` instead; the access dialog always shows the path Kook
will actually use.

## Using it

1. Pick a process on the left, or **Launch a program**. The access chip at the
   top right says whether Kook can read any of your processes or only the ones
   it started.
2. Choose a value type and a scope, type a value, and press **First scan**. If
   you do not know the value, press **Unknown value**; then change it in the
   game and use **Changed value** or **Increased value** on the next scan.
3. Select a match and **Add to table**. Give it a description, a value and
   freeze it. The game is written every 60 ms while the entry is frozen.
4. **Memory** reads any address you have; select a result and use **View in
   memory** to jump there. Bytes written in the write box go live.
5. **Save** the table to keep the addresses and descriptions. Tables live in
   `~/.local/share/kook/tables`. Loading one never turns freezing on by
   itself, because an address from an earlier launch may now belong to
   something else.

### Shortcuts

| Key | Action |
| --- | --- |
| `?` / F1 | Show or hide the shortcuts |
| `Q` / Ctrl+Q | Quit (asks first if a table has unsaved changes) |
| `1` `2` `3` | Scan, table, memory |
| F5 | Refresh the process list |
| Ctrl+F | Filter the process list |
| `L` | Launch a program |
| `Space` | First scan |
| `A` | Add the selected scan result to the table |
| `M` | Show the selected result in memory |
| `F` | Freeze or unfreeze the selected table entry |
| `E` | Edit the selected table entry |
| `Delete` | Remove the selected table entry |
| `Esc` | Leave the field or dialog |

Single-key shortcuts wait while a text field has the keyboard, so typing
`q` into the filter does not quit.

## How it is built

The window is Qt Quick in `src/Main.qml`; `Backend` owns the models and
hands every slow operation to `ScanWorker` on its own thread. The scanner is
plain C++ over a `MemoryAccess` interface with two implementations:

- `LocalMemoryAccess` uses `process_vm_readv`/`process_vm_writev`, falling
  back to `/proc/<pid>/mem`. It works when Kook is an ancestor or has the
  capability itself.
- `HelperClient` starts `kook-helper`, which holds `CAP_SYS_PTRACE` and
  serves framed reads and writes over a Unix socket. The protocol uses
  length-prefixed binary frames, so a 4 MB scan chunk is one memcpy rather
  than a base64 string.

Scans read 4 MB chunks, compare exact bit patterns for exact scans, and on the
next scan read the candidates a page at a time. Unknown scans can produce
millions of addresses, so the result list is capped at 2,000,000; narrow the
scope or use the module filter when that happens. Freezes are written as a
batch every 60 ms by the worker.

The table format is JSON with the address, type, value, description and the
process name it was made for, written through `QSaveFile`. Tables are saved
under `~/.local/share/kook/tables/`.

## Tests

`bin/test` builds everything and runs the suite offscreen. It covers value
parsing, memory map parsing, the scanner against a real child process, writes
that the child confirms it saw, next scans, the permission helper's handshake,
launching a process and attaching to it, the table file round trip, the theme
and translator, both catalogs, and the real window driven through a complete
scan and freeze. The window test also writes full-window screenshots to the system temp directory; the two in `docs/` came from it.

The GitHub workflow builds the same way in an Arch container.

## Known limits

- Addresses are absolute. A game that moves its data on restart (almost all of
  them) needs pointers; there is no pointer scan yet.
- No string or UTF-16 scans, pointer scan, speed hack, or scripting engine.
- The result list cap is 2,000,000 addresses.
- Anti-cheat, `/proc` hardening, or a process that is not dumpable will refuse
  the read. Kook reports it instead of working around it.
- The helper's capability is per file and is lost when the file is replaced;
  reapply it after an update.
- The app is tested on Qt 6.12 on Arch/Omarchy, x86-64.

## License

MIT. The theme and translator follow Omarchy's app templates, also MIT.
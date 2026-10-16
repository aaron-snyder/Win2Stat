# Win2Stat

Win2Stat is a native Windows disk visualizer and file explorer built directly on
[raylib](https://www.raylib.com/). It combines a live, size-weighted storage map
with the file actions that classic disk analyzers leave to another app.

## What is implemented

- Fast Win32-native, bounded-parallel scanning across all fixed volumes
- Low-overhead tree storage that avoids duplicating absolute paths for every file
- Nested, color-coded treemap with hover details and drill-down navigation
- Searchable list view and expandable directory navigator
- Combined `THIS PC` map plus fixed, removable, and network volume switching
- File and folder creation, rename, and permanent deletion
- Open files with their registered Windows application
- Built-in editor for text, code, and configuration files up to 2 MB
- Cyberpunk-native UI rendered entirely through raylib (no browser/webview)
- Bundled high-DPI Oxanium HUD typography with Consolas for the built-in editor

## Build on Windows

Requirements: Visual Studio 2022 with Desktop C++ tools and CMake, or a recent
CMake plus MinGW-w64. CMake downloads the pinned raylib 5.5 source during the
first configure.

```powershell
cmake -S . -B build
cmake --build build --config Release
```

The executable is `build/Release/Win2Stat.exe` for Visual Studio generators,
or `build/Win2Stat.exe` for single-config generators.

If CMake is not on `PATH`, run `scripts/build.ps1`; it discovers Visual Studio's
bundled CMake automatically.

## Controls

- Single click selects a tile or list row; double click opens or drills in
- `Backspace` navigates to the parent folder
- `Ctrl+F` focuses search, `Ctrl+R` rescans, `Ctrl+N` creates a file
- `F2` renames, `Delete` permanently deletes the selection
- `Ctrl+S` saves an open text file

Scanning an entire system drive can take time. Reparse points and symbolic links
are intentionally skipped so junctions cannot create cycles or inflate totals.

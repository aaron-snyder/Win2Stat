# Win2Stat

Win2Stat is a native Windows disk visualizer and file explorer built directly on
[raylib](https://www.raylib.com/). It combines a live, size-weighted storage map
with the file actions that classic disk analyzers leave to another app.

## What is implemented

- Fast Win32-native, bounded-parallel scanning across all fixed volumes
- Low-overhead tree storage that avoids duplicating absolute paths for every file
- Nested, color-coded treemap with hover details and drill-down navigation
- Searchable list view and expandable directory navigator
- Resizable, decorated window that starts within the monitor's usable desktop area
- Scrollbars and mouse-wheel scrolling in the folder navigator, list, details, and editor
- Combined `THIS PC` map plus fixed, removable, and network volume switching
- File and folder creation, rename, and permanent deletion
- Open files with their registered Windows application
- Built-in editor for text, code, and configuration files up to 2 MB
- Save/discard/cancel prompt for unsaved edits; failed saves preserve the original file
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

- The app launches windowed; use the title bar to resize, maximize, or restore it
- In smaller windows, **FOLDERS** opens the collapsible directory navigator
- Use **MAP** or **LIST** to switch views; use the wheel or drag a scrollbar to scroll
- Single click selects a tile or list row; double click opens or drills in
- **NEW FILE** and **NEW FOLDER** create items in the displayed folder
- Select an item for **OPEN**, **EDIT**, **RENAME**, and **DELETE** actions in the right pane
- `Backspace` navigates to the parent folder when not typing
- `Ctrl+F` focuses search, `Ctrl+R` rescans, `Ctrl+N` creates a file, `Ctrl+Shift+N` creates a folder
- `F2` renames; `Delete` asks for confirmation before permanently deleting the selection
- Click the text editor or **EDIT** to modify a text file; `Ctrl+S` or **SAVE CHANGES** saves it
- In the editor, `Backspace` and `Delete` only edit text; `Shift` + wheel scrolls horizontally
- `Escape` cancels a dialog or leaves the editor's keyboard focus

Creation, renaming, saving, and deletion update the current view without scanning the
entire drive again. Drive roots and the root of the current scan cannot be renamed
or deleted. Binary files and text files over 2 MB open in their registered Windows app.

Scanning an entire system drive can take time. Reparse points and symbolic links
are intentionally skipped so junctions cannot create cycles or inflate totals.

## Regression checks

The optional Windows tests use a hidden OpenGL window and disposable files under
the build directory. They cover window bounds, resized layouts, scrolling, input
focus, modal isolation, file operations, failed saves, and unsaved changes.

```powershell
cmake -S . -B build -DWIN2STAT_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Installer

`installer/Win2Stat.iss` packages the Release build into `dist/Win2Stat-Setup.exe`
with [Inno Setup 6](https://jrsoftware.org/isinfo.php). It installs per-user (no admin),
adds Start menu and desktop shortcuts, and registers an uninstaller.

```powershell
cmake -S . -B build-dist
cmake --build build-dist --config Release
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" installer\Win2Stat.iss
```

// Exercise the actual app against a disposable filesystem and deterministic input.
// Rendering still uses raylib/OpenGL, in a hidden native window.
#include "raylib.h"
#include <array>
#include <iostream>
#include <stdexcept>

namespace input {
std::array<bool, 512> pressed{}, down{};
Vector2 mouse{-100, -100}, wheel{};
bool click = false, held = false;
bool KeyPressed(int key) { return pressed.at(key); }
bool KeyDown(int key) { return down.at(key); }
bool KeyRepeat(int) { return false; }
bool MousePressed(int) { return click; }
bool MouseDown(int) { return held; }
Vector2 MousePosition() { return mouse; }
int MouseX() { return static_cast<int>(mouse.x); }
int MouseY() { return static_cast<int>(mouse.y); }
float Wheel() { return wheel.y; }
Vector2 WheelV() { return wheel; }
int Character() { return 0; }
void Reset() { pressed.fill(false); down.fill(false); mouse = {-100, -100}; wheel = {}; click = held = false; }
}

#define WIN2STAT_TEST
#define IsKeyPressed input::KeyPressed
#define IsKeyDown input::KeyDown
#define IsKeyPressedRepeat input::KeyRepeat
#define IsMouseButtonPressed input::MousePressed
#define IsMouseButtonDown input::MouseDown
#define GetMousePosition input::MousePosition
#define GetMouseX input::MouseX
#define GetMouseY input::MouseY
#define GetMouseWheelMove input::Wheel
#define GetMouseWheelMoveV input::WheelV
#define GetCharPressed input::Character
#include "../src/main.cpp"

static void Check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
static std::string Read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

struct AppTests {
    static void Frame(App& app) { app.Update(); BeginDrawing(); app.Draw(); EndDrawing(); }
    static void Ready(App& app) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!app.tree_ && std::chrono::steady_clock::now() < deadline) {
            app.Update(); std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        Check(app.tree_ != nullptr, "Scan did not complete");
    }
    static void Modal(App& app, ModalType type, const std::string& name) {
        app.OpenModal(type); app.modalInput_.value = name; app.PerformModal();
        Check(app.modal_ == ModalType::None, "File operation failed");
        Frame(app);
    }
    static void Run(const fs::path& fixture) {
        App app(fixture);
        Ready(app);
        Check(!IsWindowFullscreen() && !IsWindowMaximized() && !IsWindowState(FLAG_WINDOW_UNDECORATED), "Startup must be windowed with decorations");
        RECT rect{}; auto hwnd = static_cast<HWND>(GetWindowHandle()); GetWindowRect(hwnd, &rect);
        MONITORINFO monitor{sizeof(MONITORINFO)}; GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
        Check(rect.left >= monitor.rcWork.left && rect.top >= monitor.rcWork.top && rect.right <= monitor.rcWork.right && rect.bottom <= monitor.rcWork.bottom, "Startup window exceeds desktop work area");
        Check((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION, "Caption missing");

        std::vector<std::pair<Node*, int>> rows;
        app.CollectTreeRows(app.tree_.get(), 0, rows);
        Check(rows.size() >= 27, "Sidebar hides folders beyond the first eight");
        auto* nested = app.FindByPath(app.tree_.get(), fixture / L"folder00" / L"nested");
        Check(nested != nullptr, "Nested folder missing");
        app.Navigate(nested);
        Modal(app, ModalType::NewFile, "draft.txt");
        auto* draft = app.selected_;
        Check(app.current_ == nested && app.view_ == ViewMode::List && !app.scanner_.Progress().running, "Creating must keep the current folder and expose zero-byte files");
        app.InsertEditor("abc\r\nline two");
        Check(app.SaveEditor(), "Save failed");
        Check(Read(fixture / L"folder00" / L"nested" / L"draft.txt") == "abc\r\nline two", "Saved contents differ");
        Check(draft->size == 13 && nested->size == 13, "Save did not update size totals");

        app.editorCaret_ = 1; app.editorFocused_ = true;
        input::pressed[KEY_DELETE] = true; app.Update(); input::Reset();
        Check(app.editorText_ == "ac\r\nline two" && app.modal_ == ModalType::None, "Delete in editor invoked file deletion");
        input::pressed[KEY_BACKSPACE] = true; app.Update(); input::Reset();
        Check(app.current_ == nested && app.editorText_ == "c\r\nline two", "Backspace in editor navigated away");
        app.SaveEditor();

        app.search_.active = true;
        input::pressed[KEY_DELETE] = input::pressed[KEY_BACKSPACE] = true;
        app.Update(); input::Reset(); app.search_.active = false;
        Check(app.current_ == nested && app.modal_ == ModalType::None, "Search leaked destructive/navigation shortcuts");

        app.OpenModal(ModalType::Rename); Frame(app);
        input::mouse = {300, 150}; input::click = true; Frame(app); input::Reset();
        Check(app.modal_ == ModalType::Rename && app.selected_ == draft, "Modal allowed background interactions");
        input::pressed[KEY_DELETE] = true; app.Update(); input::Reset();
        Check(app.modal_ == ModalType::Rename, "Modal leaked Delete shortcut");
        app.modalInput_.value = "renamed.txt"; app.PerformModal();
        Check(fs::exists(fixture / L"folder00" / L"nested" / L"renamed.txt") && !fs::exists(fixture / L"folder00" / L"nested" / L"draft.txt"), "Rename failed");
        Check(app.editorPath_ == fixture / L"folder00" / L"nested" / L"renamed.txt" && app.current_ == nested, "Rename lost editor/current directory");

        app.InsertEditor("unsaved");
        app.NavigateUp();
        Check(app.modal_ == ModalType::Unsaved && app.current_ == nested, "Navigation silently discarded edits");
        app.FinishUnsaved(true);
        Check(app.current_ == nested->parent && Read(fixture / L"folder00" / L"nested" / L"renamed.txt").starts_with("unsaved"), "Save-and-continue failed");
        app.Select(nested);
        Modal(app, ModalType::Rename, "moved");
        Check(NodePath(draft) == fixture / L"folder00" / L"moved" / L"renamed.txt", "Directory rename left stale child paths");
        app.Navigate(nested); app.Select(draft);

        std::string original = Read(app.editorPath_);
        Check(SetFileAttributesW(app.editorPath_.c_str(), FILE_ATTRIBUTE_READONLY), "Could not set test file read-only");
        app.InsertEditor("failure");
        Check(!app.SaveEditor() && app.editorDirty_, "Failed save reported success");
        Check(Read(app.editorPath_) == original, "Failed save damaged the original");
        SetFileAttributesW(app.editorPath_.c_str(), FILE_ATTRIBUTE_NORMAL);
        app.editorDirty_ = false; app.LoadEditor(app.editorPath_);

        app.InsertEditor("discard this");
        app.OpenModal(ModalType::Rename);
        Check(app.modal_ == ModalType::Unsaved, "Rename silently discarded edits");
        app.FinishUnsaved(false);
        Check(app.modal_ == ModalType::Rename && !app.editorDirty_ && app.editorText_ == original, "Discard retained unsaved text marked as saved");
        app.modal_ = ModalType::None;

        app.OpenModal(ModalType::NewFile); app.modalInput_.value = "renamed.txt"; app.PerformModal();
        Check(app.modal_ == ModalType::NewFile && Read(app.editorPath_) == original, "Create overwrote an existing file");
        app.modalInput_.value = "../escape.txt"; app.PerformModal();
        Check(app.modal_ == ModalType::NewFile && !fs::exists(fixture / L"folder00" / L"escape.txt"), "Name escaped the target directory");
        app.modal_ = ModalType::None;
        Modal(app, ModalType::NewFolder, "new folder");
        Check(fs::is_directory(fixture / L"folder00" / L"moved" / L"new folder"), "Create folder failed");
        app.Select(draft);
        app.OpenModal(ModalType::DeleteConfirm); app.PerformModal();
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (app.deleteInProgress_ && std::chrono::steady_clock::now() < deadline) { app.PollDelete(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        Check(!app.deleteInProgress_ && !fs::exists(fixture / L"folder00" / L"moved" / L"renamed.txt"), "File deletion failed");
        Check(!app.editorOpen_ && nested->fileCount == 0 && nested->size == 0, "Deletion left stale editor or totals");
        app.Select(nested); app.OpenModal(ModalType::DeleteConfirm); app.PerformModal();
        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (app.deleteInProgress_ && std::chrono::steady_clock::now() < deadline) { app.PollDelete(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        Check(!fs::exists(fixture / L"folder00" / L"moved") && app.current_->name == "folder00", "Recursive delete/current folder recovery failed");
        app.Navigate(app.tree_.get());
        Check(!app.CanDeleteSelected(), "Scan root can be deleted");
        app.OpenModal(ModalType::Rename); Check(app.modal_ == ModalType::None, "Scan root can be renamed");

        SetWindowSize(800, 480); Frame(app); Frame(app);
        app.view_ = ViewMode::List;
        input::mouse = {300, 300}; input::wheel.y = -0.25f; Frame(app); input::Reset();
        Check(app.listScroll_.offset > 0, "Fractional wheel delta was dropped");
        input::mouse = {300, 300}; input::wheel.y = -1000; Frame(app); input::Reset();
        float expected = MaxScroll(static_cast<float>(app.VisibleChildren().size()) * 43, GetScreenHeight() - 274.0f);
        Check(std::abs(app.listScroll_.offset - expected) < 1, "List can scroll beyond the last full page");
        app.search_.value = "no matches"; Frame(app); Check(app.listScroll_.offset == 0, "Filtered list retained invalid scroll offset");
        app.search_.value.clear(); app.sidebarOpen_ = true;
        input::mouse = {100, 300}; input::wheel.y = -10; Frame(app); input::Reset();
        Check(app.sidebarScroll_.offset > 0, "Folder sidebar cannot scroll");
        app.sidebarOpen_ = false;

        auto* longFile = app.FindByPath(app.tree_.get(), fixture / L"long.txt");
        app.Select(longFile); app.editorCaret_ = app.editorText_.size(); app.editorFollowCaret_ = true;
        Frame(app); Check(app.editorScroll_.offset > 0 && app.editorHorizontal_.offset > 0, "Editor did not follow caret on long lines/files");
        TakeScreenshot(PathText(fixture.parent_path() / L"ui-800x480.png").c_str());
        app.view_ = ViewMode::Map; app.Navigate(app.tree_.get()); Frame(app);
        Check(!app.tiles_.empty(), "Treemap is empty");
        Rectangle before = app.cachedMapRect_;
        SetWindowSize(1280, 800); Frame(app); Frame(app);
        Check(app.cachedMapRect_.width != before.width && app.cachedMapRect_.height != before.height, "Treemap did not relayout on resize");
        for (const auto& tile : app.tiles_) {
            Check(tile.rect.x >= app.cachedMapRect_.x && tile.rect.y >= app.cachedMapRect_.y && tile.rect.x + tile.rect.width <= app.cachedMapRect_.x + app.cachedMapRect_.width + 1 && tile.rect.y + tile.rect.height <= app.cachedMapRect_.y + app.cachedMapRect_.height + 1, "Treemap extends beyond content bounds");
        }
        TakeScreenshot(PathText(fixture.parent_path() / L"ui-1280x800.png").c_str());
        Check(gClips.empty(), "Unbalanced clipping stack");
    }
};

int main() {
    fs::path artifacts = fs::current_path() / L"test-artifacts";
    fs::create_directories(artifacts);
    // Unique directory: cleanup can only affect files created by this test run.
    fs::path fixture = artifacts / (L"fixture-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    try {
        for (auto bad : {"", ".", "..", "../escape", "C:\\escape", "a/b", "a:b", "CON.txt", "LPT1", "bad.", "bad "}) Check(!ValidItemName(bad), "Invalid item name accepted");
        Check(ValidItemName("notes.txt") && ValidItemName("New folder") && ValidItemName("caf\xc3\xa9.txt"), "Valid item name rejected");
        for (auto area : {WindowSize{1366, 720}, WindowSize{1920, 1040}, WindowSize{800, 560}}) {
            auto size = StartupSize(area.width, area.height);
            Check(size.width < area.width && size.height < area.height, "Startup size doesn't fit");
        }
        fs::create_directories(fixture / L"folder00" / L"nested");
        for (int i = 1; i <= 25; ++i) fs::create_directories(fixture / (L"folder" + std::to_wstring(i)));
        for (int i = 0; i < 40; ++i) { std::ofstream file(fixture / (L"file" + std::to_wstring(i) + L".txt")); file << "Test file " << i; }
        { std::ofstream file(fixture / L"long.txt"); for (int i = 0; i < 100; ++i) file << std::string(180, 'x') << '\n'; file << std::string(180, 'z'); }
        AppTests::Run(fixture);
        fs::remove_all(fixture);
        std::cout << "PASS: window bounds, rendering, scrolling, focus, modal isolation, create/edit/save/rename/delete, error handling, unsaved edits\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << "\nFixture retained: " << fixture << '\n';
        return 1;
    }
}

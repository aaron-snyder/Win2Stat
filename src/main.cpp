#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "raylib.h"

// Win32 and raylib intentionally use a few of the same function names. Rename
// those Win32 declarations while including the platform headers, then expose
// the raylib names normally to the rest of this translation unit.
#define NOGDI
#define CloseWindow CloseWindowWin32
#define ShowCursor ShowCursorWin32
#include <windows.h>
#include <shellapi.h>
#undef CloseWindow
#undef ShowCursor
#undef LoadImage
#undef DrawText
#undef DrawTextEx

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <memory>
#include <mutex>
#include <optional>
#include <semaphore>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace theme {
constexpr Color bg{5, 7, 15, 255};
constexpr Color panel{10, 14, 27, 244};
constexpr Color panel2{13, 19, 35, 255};
constexpr Color edge{31, 48, 73, 255};
constexpr Color muted{114, 132, 157, 255};
constexpr Color text{225, 239, 255, 255};
constexpr Color cyan{0, 229, 255, 255};
constexpr Color magenta{255, 45, 174, 255};
constexpr Color violet{126, 91, 255, 255};
constexpr Color lime{105, 255, 185, 255};
constexpr Color amber{255, 196, 82, 255};
constexpr Color danger{255, 67, 101, 255};
}

static Font gUiFont{};
static Font gMonoFont{};
static bool gUiFontLoaded = false;
static bool gMonoFontLoaded = false;

static Font UiFont() { return gUiFontLoaded ? gUiFont : GetFontDefault(); }
static Font MonoFont() { return gMonoFontLoaded ? gMonoFont : UiFont(); }
static float UiSpacing(float size) { return size >= 16 ? .4f : .2f; }

static std::string Narrow(const std::wstring& ws) {
    if (ws.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), n, nullptr, nullptr);
    return out;
}

static std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

static std::string PathText(const fs::path& p) { return Narrow(p.wstring()); }

static std::string NameOf(const fs::path& p) {
    auto s = Narrow(p.filename().wstring());
    return s.empty() ? PathText(p) : s;
}

static std::string FormatBytes(uint64_t bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 5) { value /= 1024.0; ++unit; }
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(unit == 0 ? 0 : (value >= 100 ? 0 : value >= 10 ? 1 : 2)) << value << ' ' << units[unit];
    return ss.str();
}

static std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static bool Contains(Rectangle r, Vector2 p) { return CheckCollisionPointRec(p, r); }

static void FillRound(Rectangle r, float roundness, Color c) {
    float cut = std::clamp(3.0f + roundness * 18.0f, 3.0f, 9.0f);
    Vector2 points[8] = {
        {r.x + cut, r.y}, {r.x + r.width - cut, r.y}, {r.x + r.width, r.y + cut},
        {r.x + r.width, r.y + r.height - cut}, {r.x + r.width - cut, r.y + r.height},
        {r.x + cut, r.y + r.height}, {r.x, r.y + r.height - cut}, {r.x, r.y + cut}
    };
    DrawTriangleFan(points, 8, c);
}

static void StrokeRound(Rectangle r, float roundness, Color c, float thick = 1.0f) {
    float cut = std::clamp(3.0f + roundness * 18.0f, 3.0f, 9.0f);
    Vector2 points[8] = {
        {r.x + cut, r.y}, {r.x + r.width - cut, r.y}, {r.x + r.width, r.y + cut},
        {r.x + r.width, r.y + r.height - cut}, {r.x + r.width - cut, r.y + r.height},
        {r.x + cut, r.y + r.height}, {r.x, r.y + r.height - cut}, {r.x, r.y + cut}
    };
    for (int i = 0; i < 8; ++i) DrawLineEx(points[i], points[(i + 1) % 8], thick, c);
}

static void Label(const std::string& value, float x, float y, float size, Color color = theme::text) {
    size = std::max(12.0f, size);
    DrawTextEx(UiFont(), value.c_str(), {std::round(x), std::round(y)}, size, UiSpacing(size), color);
}

static void MonoLabel(const std::string& value, float x, float y, float size, Color color = theme::text) {
    size = std::max(12.0f, size);
    DrawTextEx(MonoFont(), value.c_str(), {std::round(x), std::round(y)}, size, 0, color);
}

static std::string Elide(const std::string& s, float maxWidth, float size) {
    size = std::max(12.0f, size);
    if (MeasureTextEx(UiFont(), s.c_str(), size, UiSpacing(size)).x <= maxWidth) return s;
    std::string out = s;
    while (out.size() > 3 && MeasureTextEx(UiFont(), (out + "...").c_str(), size, UiSpacing(size)).x > maxWidth) out.pop_back();
    return out + "...";
}

static Color WithAlpha(Color c, unsigned char a) { c.a = a; return c; }
static Color Mix(Color a, Color b, float t) {
    return {static_cast<unsigned char>(a.r + (b.r - a.r) * t), static_cast<unsigned char>(a.g + (b.g - a.g) * t), static_cast<unsigned char>(a.b + (b.b - a.b) * t), static_cast<unsigned char>(a.a + (b.a - a.a) * t)};
}

enum class Kind { Folder, Image, Video, Audio, Archive, Code, Document, Executable, Other };

static Kind KindFor(const fs::path& p, bool isDir) {
    if (isDir) return Kind::Folder;
    auto ext = Lower(Narrow(p.extension().wstring()));
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".gif" || ext == ".bmp" || ext == ".webp") return Kind::Image;
    if (ext == ".mp4" || ext == ".mov" || ext == ".mkv" || ext == ".avi" || ext == ".webm") return Kind::Video;
    if (ext == ".mp3" || ext == ".wav" || ext == ".flac" || ext == ".aac" || ext == ".ogg") return Kind::Audio;
    if (ext == ".zip" || ext == ".7z" || ext == ".rar" || ext == ".tar" || ext == ".gz") return Kind::Archive;
    if (ext == ".cpp" || ext == ".c" || ext == ".h" || ext == ".hpp" || ext == ".cs" || ext == ".js" || ext == ".ts" || ext == ".py" || ext == ".rs" || ext == ".json" || ext == ".xml" || ext == ".html" || ext == ".css" || ext == ".md") return Kind::Code;
    if (ext == ".txt" || ext == ".doc" || ext == ".docx" || ext == ".pdf" || ext == ".xls" || ext == ".xlsx" || ext == ".ppt" || ext == ".pptx") return Kind::Document;
    if (ext == ".exe" || ext == ".msi" || ext == ".dll" || ext == ".sys") return Kind::Executable;
    return Kind::Other;
}

static Color KindColor(Kind k) {
    switch (k) {
        case Kind::Folder: return theme::cyan;
        case Kind::Image: return theme::magenta;
        case Kind::Video: return theme::violet;
        case Kind::Audio: return theme::lime;
        case Kind::Archive: return theme::amber;
        case Kind::Code: return {66, 155, 255, 255};
        case Kind::Document: return {74, 228, 194, 255};
        case Kind::Executable: return theme::danger;
        default: return {124, 139, 168, 255};
    }
}

static const char* KindName(Kind k) {
    switch (k) {
        case Kind::Folder: return "FOLDER"; case Kind::Image: return "IMAGE"; case Kind::Video: return "VIDEO";
        case Kind::Audio: return "AUDIO"; case Kind::Archive: return "ARCHIVE"; case Kind::Code: return "CODE";
        case Kind::Document: return "DOCUMENT"; case Kind::Executable: return "EXECUTABLE"; default: return "OTHER";
    }
}

struct Node {
    Node* parent = nullptr;
    fs::path path;
    std::string name;
    bool directory = false;
    uint64_t size = 0;
    uint64_t fileCount = 0;
    uint64_t folderCount = 0;
    Kind kind = Kind::Other;
    std::vector<std::unique_ptr<Node>> children;
};

static fs::path NodePath(const Node* node) {
    if (!node) return {};
    if (!node->path.empty()) return node->path;
    return node->parent ? NodePath(node->parent) / Widen(node->name) : fs::path{};
}

struct ScanProgress {
    std::atomic<bool> running{false};
    std::atomic<bool> cancel{false};
    std::atomic<uint64_t> files{0};
    std::atomic<uint64_t> folders{0};
    std::atomic<uint64_t> bytes{0};
    std::mutex pathMutex;
    std::string currentPath;
};

class Scanner {
public:
    Scanner() : slots_(std::clamp(std::thread::hardware_concurrency(), 2u, 12u)) {}
    ~Scanner() { Stop(); }

    void Start(const fs::path& root) {
        Start(std::vector<fs::path>{root});
    }

    void Start(const std::vector<fs::path>& roots) {
        Stop();
        progress_.cancel = false;
        progress_.running = true;
        progress_.files = progress_.folders = progress_.bytes = 0;
        {
            std::scoped_lock lock(resultMutex_);
            result_.reset();
        }
        worker_ = std::thread([this, roots] {
            std::unique_ptr<Node> tree;
            if (roots.size() == 1) tree = ScanDirectory(roots.front(), 0);
            else {
                tree = std::make_unique<Node>();
                tree->name = "THIS PC"; tree->directory = true; tree->kind = Kind::Folder;
                for (const auto& root : roots) {
                    if (progress_.cancel) break;
                    auto volume = ScanDirectory(root, 0);
                    if (!volume) continue;
                    tree->size += volume->size; tree->fileCount += volume->fileCount;
                    tree->folderCount += volume->folderCount + 1;
                    tree->children.push_back(std::move(volume));
                }
                std::sort(tree->children.begin(), tree->children.end(), [](const auto& a, const auto& b) { return a->size > b->size; });
            }
            if (!progress_.cancel) {
                std::scoped_lock lock(resultMutex_);
                result_ = std::move(tree);
            }
            progress_.running = false;
        });
    }

    void Stop() {
        progress_.cancel = true;
        if (worker_.joinable()) worker_.join();
        progress_.running = false;
    }

    std::unique_ptr<Node> TakeResult() {
        std::scoped_lock lock(resultMutex_);
        return std::move(result_);
    }

    ScanProgress& Progress() { return progress_; }

private:
    std::unique_ptr<Node> ScanDirectory(const fs::path& path, int depth) {
        if (progress_.cancel) return {};
        auto node = std::make_unique<Node>();
        node->path = path;
        node->name = NameOf(path);
        node->directory = true;
        node->kind = Kind::Folder;
        uint64_t folderNumber = progress_.folders.fetch_add(1, std::memory_order_relaxed) + 1;
        if ((folderNumber & 127u) == 1u) {
            std::scoped_lock lock(progress_.pathMutex);
            progress_.currentPath = PathText(path);
        }
        fs::path wildcard = path / L"*";
        WIN32_FIND_DATAW data{};
        HANDLE find = FindFirstFileExW(wildcard.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE) return node;

        struct FindCloser { HANDLE h; ~FindCloser() { if (h != INVALID_HANDLE_VALUE) FindClose(h); } } closer{find};
        std::vector<std::future<std::unique_ptr<Node>>> pending;
        uint64_t directFiles = 0, directBytes = 0;
        do {
            if (progress_.cancel) break;
            if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) continue;
            fs::path childPath = path / data.cFileName;
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                if (depth < 2 && slots_.try_acquire()) {
                    pending.push_back(std::async(std::launch::async, [this, childPath, depth] {
                        struct Release { std::counting_semaphore<64>& s; ~Release() { s.release(); } } release{slots_};
                        return ScanDirectory(childPath, depth + 1);
                    }));
                } else {
                    AddChild(*node, ScanDirectory(childPath, depth + 1));
                }
            } else {
                auto child = std::make_unique<Node>();
                child->name = Narrow(data.cFileName);
                child->directory = false;
                child->size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
                child->fileCount = 1;
                child->kind = KindFor(fs::path(data.cFileName), false);
                ++directFiles; directBytes += child->size;
                AddChild(*node, std::move(child));
            }
        } while (FindNextFileW(find, &data));
        progress_.files.fetch_add(directFiles, std::memory_order_relaxed);
        progress_.bytes.fetch_add(directBytes, std::memory_order_relaxed);
        for (auto& future : pending) {
            if (progress_.cancel) break;
            AddChild(*node, future.get());
        }
        std::sort(node->children.begin(), node->children.end(), [](const auto& a, const auto& b) { return a->size > b->size; });
        return node;
    }

    static void AddChild(Node& parent, std::unique_ptr<Node> child) {
        if (!child) return;
        child->parent = &parent;
        parent.size += child->size;
        parent.fileCount += child->fileCount;
        parent.folderCount += child->folderCount + (child->directory ? 1 : 0);
        parent.children.push_back(std::move(child));
    }

    ScanProgress progress_;
    std::thread worker_;
    std::mutex resultMutex_;
    std::unique_ptr<Node> result_;
    std::counting_semaphore<64> slots_;
};

struct Tile { Rectangle rect{}; Node* node = nullptr; int depth = 0; };

static void LayoutBinary(const std::vector<Node*>& nodes, size_t first, size_t last, Rectangle rect, int depth, std::vector<Tile>& out) {
    if (first >= last || rect.width < 2 || rect.height < 2) return;
    if (last - first == 1) {
        out.push_back({rect, nodes[first], depth});
        return;
    }
    uint64_t total = 0;
    for (size_t i = first; i < last; ++i) total += std::max<uint64_t>(1, nodes[i]->size);
    uint64_t half = total / 2, acc = 0;
    size_t split = first + 1;
    uint64_t best = UINT64_MAX;
    for (size_t i = first; i < last - 1; ++i) {
        acc += std::max<uint64_t>(1, nodes[i]->size);
        uint64_t diff = acc > half ? acc - half : half - acc;
        if (diff < best) { best = diff; split = i + 1; }
    }
    uint64_t a = 0;
    for (size_t i = first; i < split; ++i) a += std::max<uint64_t>(1, nodes[i]->size);
    float ratio = total ? static_cast<float>(a) / static_cast<float>(total) : 0.5f;
    if (rect.width >= rect.height) {
        float w = rect.width * ratio;
        LayoutBinary(nodes, first, split, {rect.x, rect.y, w, rect.height}, depth, out);
        LayoutBinary(nodes, split, last, {rect.x + w, rect.y, rect.width - w, rect.height}, depth, out);
    } else {
        float h = rect.height * ratio;
        LayoutBinary(nodes, first, split, {rect.x, rect.y, rect.width, h}, depth, out);
        LayoutBinary(nodes, split, last, {rect.x, rect.y + h, rect.width, rect.height - h}, depth, out);
    }
}

static void BuildTiles(const std::vector<Node*>& nodes, Rectangle rect, int depth, std::vector<Tile>& out) {
    if (nodes.empty() || depth > 4 || rect.width < 8 || rect.height < 8) return;
    std::vector<Tile> level;
    LayoutBinary(nodes, 0, nodes.size(), rect, depth, level);
    for (auto& tile : level) {
        tile.rect = {tile.rect.x + 1, tile.rect.y + 1, std::max(0.0f, tile.rect.width - 2), std::max(0.0f, tile.rect.height - 2)};
        out.push_back(tile);
        if (tile.node->directory && tile.rect.width > 50 && tile.rect.height > 42) {
            std::vector<Node*> children;
            children.reserve(tile.node->children.size());
            for (auto& child : tile.node->children) children.push_back(child.get());
            BuildTiles(children, {tile.rect.x + 3, tile.rect.y + 22, tile.rect.width - 6, tile.rect.height - 25}, depth + 1, out);
        }
    }
}

struct TextField {
    std::string value;
    bool active = false;
    float caretBlink = 0;

    bool Draw(Rectangle r, const char* placeholder, bool submitOnEnter = false) {
        Vector2 mouse = GetMousePosition();
        if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) active = Contains(r, mouse);
        bool submit = false;
        if (active) {
            int c;
            while ((c = GetCharPressed()) > 0) if (c >= 32 && c < 127 && value.size() < 2048) value.push_back(static_cast<char>(c));
            if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !value.empty()) value.pop_back();
            if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_V)) {
                const char* clip = GetClipboardText(); if (clip) value += clip;
            }
            if (submitOnEnter && IsKeyPressed(KEY_ENTER)) submit = true;
        }
        FillRound(r, .18f, active ? Color{17, 27, 47, 255} : theme::panel2);
        StrokeRound(r, .18f, active ? theme::cyan : theme::edge, active ? 1.5f : 1.0f);
        auto shown = value.empty() && !active ? std::string(placeholder) : value;
        Label(Elide(shown, r.width - 24, 17), r.x + 12, r.y + (r.height - 17) / 2, 17, value.empty() && !active ? theme::muted : theme::text);
        caretBlink += GetFrameTime();
        if (active && std::fmod(caretBlink, 1.0f) < .55f) {
            float cx = r.x + 12 + MeasureTextEx(UiFont(), value.c_str(), 17, UiSpacing(17)).x;
            if (cx < r.x + r.width - 8) DrawLineEx({cx, r.y + 10}, {cx, r.y + r.height - 10}, 1.5f, theme::cyan);
        }
        return submit;
    }
};

static bool Button(Rectangle r, const std::string& text, Color accent = theme::cyan, bool filled = false) {
    bool hover = Contains(r, GetMousePosition());
    Color bg = filled ? WithAlpha(accent, hover ? 65 : 38) : (hover ? Color{19, 29, 48, 255} : theme::panel2);
    FillRound(r, .22f, bg);
    StrokeRound(r, .22f, hover ? accent : theme::edge, 1);
    auto sz = MeasureTextEx(UiFont(), text.c_str(), 15, UiSpacing(15));
    Label(text, r.x + (r.width - sz.x) / 2, r.y + (r.height - 15) / 2, 15, hover ? accent : theme::text);
    return hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
}

enum class ModalType { None, NewFile, NewFolder, Rename, DeleteConfirm };
enum class ViewMode { Map, List };

struct Toast { std::string text; Color color = theme::cyan; float life = 0; };

struct DeleteResult {
    bool success = false;
    std::string error;
};

static DeleteResult DeletePath(const fs::path& path) {
    if (path.empty() || path == path.root_path()) return {false, "Protected path"};
    std::error_code ec;
    if (fs::is_directory(path, ec)) fs::remove_all(path, ec);
    else fs::remove(path, ec);
    if (ec) return {false, ec.message()};
    if (fs::exists(path, ec)) return {false, ec ? ec.message() : "The item still exists"};
    return {true, {}};
}

class App {
public:
    explicit App(fs::path initialPath = {}) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT | FLAG_WINDOW_HIGHDPI);
        InitWindow(1500, 920, "Win2Stat");
        SetWindowMinSize(1120, 700);
        SetExitKey(KEY_NULL);
        LoadFonts();
        std::error_code ec;
        rootPath_ = initialPath.empty() ? fs::current_path().root_path() : fs::absolute(initialPath, ec);
        if (ec || !fs::exists(rootPath_)) rootPath_ = fs::current_path().root_path();
        RefreshDrives();
        if (initialPath.empty()) StartScanAll(); else StartScan(rootPath_);
    }

    ~App() {
        scanner_.Stop();
        if (gMonoFontLoaded) UnloadFont(gMonoFont);
        if (gUiFontLoaded) UnloadFont(gUiFont);
        CloseWindow();
    }

    void Run() {
        while (!WindowShouldClose()) {
            Update();
            BeginDrawing();
            Draw();
            EndDrawing();
        }
    }

private:
    void LoadFonts() {
        wchar_t windowsDir[MAX_PATH]{};
        GetWindowsDirectoryW(windowsDir, MAX_PATH);
        fs::path fonts = fs::path(windowsDir) / L"Fonts";
        std::vector<int> glyphs;
        glyphs.reserve(1248);
        for (int cp = 32; cp <= 0x4ff; ++cp) glyphs.push_back(cp);

        wchar_t modulePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
        fs::path bundledUi = fs::path(modulePath).parent_path() / L"assets" / L"fonts" / L"Oxanium-Medium.ttf";
        if (!fs::exists(bundledUi)) bundledUi = fs::current_path() / L"assets" / L"fonts" / L"Oxanium-Medium.ttf";
        auto uiPath = PathText(bundledUi);
        gUiFont = LoadFontEx(uiPath.c_str(), 44, glyphs.data(), static_cast<int>(glyphs.size()));
        gUiFontLoaded = gUiFont.texture.id != 0;
        if (gUiFontLoaded) SetTextureFilter(gUiFont.texture, TEXTURE_FILTER_BILINEAR);

        auto monoPath = PathText(fonts / L"consola.ttf");
        gMonoFont = LoadFontEx(monoPath.c_str(), 38, glyphs.data(), static_cast<int>(glyphs.size()));
        gMonoFontLoaded = gMonoFont.texture.id != 0;
        if (gMonoFontLoaded) SetTextureFilter(gMonoFont.texture, TEXTURE_FILTER_BILINEAR);
    }

    void RefreshDrives() {
        drives_.clear();
        wchar_t buffer[512]{};
        DWORD n = GetLogicalDriveStringsW(511, buffer);
        for (const wchar_t* p = buffer; p < buffer + n && *p; p += wcslen(p) + 1) {
            UINT type = GetDriveTypeW(p);
            if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_REMOTE) drives_.emplace_back(p);
        }
    }

    void StartScan(const fs::path& p) {
        if (deleteInProgress_) return;
        pendingVolume_.reset();
        allVolumes_ = false;
        rootPath_ = p;
        current_ = nullptr; selected_ = nullptr; tree_.reset(); tiles_.clear();
        scanner_.Start(p);
        scanStart_ = std::chrono::steady_clock::now();
        SetWindowTitle("Win2Stat - Scanning");
        toast_ = {"Scanning " + PathText(p), theme::cyan, 2.5f};
    }

    void StartScanAll() {
        if (deleteInProgress_) return;
        pendingVolume_.reset();
        std::vector<fs::path> fixed;
        for (const auto& drive : drives_) if (GetDriveTypeW(drive.c_str()) == DRIVE_FIXED) fixed.push_back(drive);
        if (fixed.empty()) { StartScan(fs::current_path().root_path()); return; }
        allVolumes_ = true; rootPath_.clear();
        current_ = nullptr; selected_ = nullptr; tree_.reset(); tiles_.clear();
        scanner_.Start(fixed);
        scanStart_ = std::chrono::steady_clock::now();
        SetWindowTitle("Win2Stat - Scanning");
        toast_ = {"Scanning this PC", theme::cyan, 3.0f};
    }

    void Rescan() { if (allVolumes_) StartScanAll(); else StartScan(rootPath_); }

    void Update() {
        PollDelete();
        if (auto result = scanner_.TakeResult()) {
            lastScanSeconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - scanStart_).count();
            tree_ = std::move(result);
            current_ = tree_.get();
            selected_ = current_;
            std::ostringstream done;
            done << "Win2Stat - " << tree_->fileCount << " files in " << std::fixed << std::setprecision(1) << lastScanSeconds_ << "s";
            SetWindowTitle(done.str().c_str());
            toast_ = {"Scanned " + FormatBytes(tree_->size) + " in " + std::to_string(static_cast<int>(std::round(lastScanSeconds_))) + "s", theme::lime, 4.0f};
            tilesDirty_ = true;
            if (pendingVolume_) {
                fs::path requested = *pendingVolume_;
                pendingVolume_.reset();
                if (auto volume = FindByPath(tree_.get(), requested.root_path())) Navigate(volume);
            }
        }
        if (toast_.life > 0) toast_.life -= GetFrameTime();
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_R)) Rescan();
        if (IsKeyPressed(KEY_BACKSPACE) && modal_ == ModalType::None && current_ && current_ != tree_.get()) NavigateUp();
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_F)) { search_.active = true; }
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_S) && editorOpen_) SaveEditor();
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_N) && current_ && !current_->path.empty()) OpenModal(ModalType::NewFile);
        if (IsKeyPressed(KEY_F2) && selected_) OpenModal(ModalType::Rename);
        if (IsKeyPressed(KEY_DELETE) && CanDeleteSelected()) OpenModal(ModalType::DeleteConfirm);
        if (modal_ == ModalType::None && editorOpen_) HandleEditorInput();
    }

    void Navigate(Node* node) {
        if (deleteInProgress_) return;
        if (!node) return;
        if (!node->directory) { Select(node); return; }
        current_ = node; selected_ = node; search_.value.clear(); tilesDirty_ = true; scroll_ = 0;
    }

    void NavigateUp() {
        if (!current_ || current_ == tree_.get()) return;
        if (allVolumes_ && current_->path == current_->path.root_path()) { Navigate(tree_.get()); return; }
        auto parent = FindByPath(tree_.get(), current_->path.parent_path());
        if (parent) Navigate(parent);
    }

    Node* FindByPath(Node* n, const fs::path& p) {
        if (!n) return nullptr;
        if (n->path == p) return n;
        for (auto& c : n->children) if (p.native().rfind(c->path.native(), 0) == 0) if (auto found = FindByPath(c.get(), p)) return found;
        return nullptr;
    }

    void ShowThisPc() {
        if (!allVolumes_) { StartScanAll(); return; }
        pendingVolume_.reset();
        if (tree_) Navigate(tree_.get());
        else if (!scanner_.Progress().running) StartScanAll();
        else toast_ = {"Still scanning", theme::cyan, 2.5f};
    }

    void ShowDrive(const fs::path& drive) {
        bool includedInScan = allVolumes_ || rootPath_.root_path() == drive.root_path();
        if (!includedInScan) { StartScan(drive); return; }
        if (tree_) {
            Node* volume = allVolumes_ ? FindByPath(tree_.get(), drive.root_path()) : tree_.get();
            if (volume) Navigate(volume);
            return;
        }
        if (scanner_.Progress().running) {
            if (allVolumes_) {
                pendingVolume_ = drive.root_path();
                toast_ = {PathText(drive) + " will open when ready", theme::cyan, 3.5f};
            }
            return;
        }
        StartScan(drive);
    }

    void Select(Node* node) {
        if (deleteInProgress_) return;
        selected_ = node;
        editorOpen_ = false;
        editorText_.clear();
        if (node && !node->directory && IsEditable(NodePath(node)) && node->size <= 2 * 1024 * 1024) LoadEditor(NodePath(node));
    }

    bool IsEditable(const fs::path& p) {
        static const std::vector<std::string> exts = {".txt", ".md", ".json", ".xml", ".yaml", ".yml", ".ini", ".cfg", ".log", ".csv", ".cpp", ".c", ".h", ".hpp", ".cs", ".js", ".ts", ".py", ".rs", ".html", ".css", ".sql", ".ps1"};
        auto ext = Lower(Narrow(p.extension().wstring()));
        return std::find(exts.begin(), exts.end(), ext) != exts.end();
    }

    void LoadEditor(const fs::path& p) {
        std::ifstream f(p, std::ios::binary);
        if (!f) return;
        editorText_.assign(std::istreambuf_iterator<char>(f), {});
        editorCaret_ = 0;
        editorOpen_ = true; editorDirty_ = false; editorScroll_ = 0;
    }

    void SaveEditor() {
        if (!selected_ || selected_->directory) return;
        std::ofstream f(NodePath(selected_), std::ios::binary | std::ios::trunc);
        if (!f) { toast_ = {"Couldn't save this file", theme::danger, 4}; return; }
        f.write(editorText_.data(), static_cast<std::streamsize>(editorText_.size()));
        editorDirty_ = false;
        toast_ = {"Saved " + selected_->name, theme::lime, 3};
    }

    void HandleEditorInput() {
        if (!editorFocused_) return;
        int c;
        while ((c = GetCharPressed()) > 0) {
            if ((c >= 32 || c == '\n') && editorText_.size() < 2 * 1024 * 1024) {
                editorText_.insert(editorCaret_, 1, static_cast<char>(c)); ++editorCaret_; editorDirty_ = true;
            }
        }
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && editorCaret_ > 0) {
            editorText_.erase(--editorCaret_, 1); editorDirty_ = true;
        }
        if ((IsKeyPressed(KEY_DELETE) || IsKeyPressedRepeat(KEY_DELETE)) && editorCaret_ < editorText_.size()) {
            editorText_.erase(editorCaret_, 1); editorDirty_ = true;
        }
        if ((IsKeyPressed(KEY_LEFT) || IsKeyPressedRepeat(KEY_LEFT)) && editorCaret_ > 0) --editorCaret_;
        if ((IsKeyPressed(KEY_RIGHT) || IsKeyPressedRepeat(KEY_RIGHT)) && editorCaret_ < editorText_.size()) ++editorCaret_;
        if (IsKeyPressed(KEY_HOME)) {
            if (editorCaret_ == 0) editorCaret_ = 0;
            else { auto start = editorText_.rfind('\n', editorCaret_ - 1); editorCaret_ = start == std::string::npos ? 0 : start + 1; }
        }
        if (IsKeyPressed(KEY_END)) { auto end = editorText_.find('\n', editorCaret_); editorCaret_ = end == std::string::npos ? editorText_.size() : end; }
        if (IsKeyPressed(KEY_UP)) MoveEditorCaret(-1);
        if (IsKeyPressed(KEY_DOWN)) MoveEditorCaret(1);
        if (IsKeyPressed(KEY_ENTER)) { editorText_.insert(editorCaret_, 1, '\n'); ++editorCaret_; editorDirty_ = true; }
        if (IsKeyPressed(KEY_TAB)) { editorText_.insert(editorCaret_, "    "); editorCaret_ += 4; editorDirty_ = true; }
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_V)) {
            const char* ctext = GetClipboardText();
            if (ctext) { editorText_.insert(editorCaret_, ctext); editorCaret_ += std::strlen(ctext); editorDirty_ = true; }
        }
    }

    void MoveEditorCaret(int direction) {
        size_t lineStart = editorText_.rfind('\n', editorCaret_ ? editorCaret_ - 1 : 0);
        lineStart = lineStart == std::string::npos ? 0 : lineStart + 1;
        size_t column = editorCaret_ - lineStart;
        if (direction < 0) {
            if (lineStart == 0) return;
            size_t previousEnd = lineStart - 1;
            size_t previousStart = previousEnd ? editorText_.rfind('\n', previousEnd - 1) : std::string::npos;
            previousStart = previousStart == std::string::npos ? 0 : previousStart + 1;
            editorCaret_ = std::min(previousStart + column, previousEnd);
        } else {
            size_t lineEnd = editorText_.find('\n', editorCaret_);
            if (lineEnd == std::string::npos) return;
            size_t nextStart = lineEnd + 1;
            size_t nextEnd = editorText_.find('\n', nextStart);
            if (nextEnd == std::string::npos) nextEnd = editorText_.size();
            editorCaret_ = std::min(nextStart + column, nextEnd);
        }
    }

    void OpenExternal(const fs::path& p) { ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

    void OpenModal(ModalType type) {
        if (deleteInProgress_) { toast_ = {"Delete in progress", theme::amber, 2}; return; }
        if ((type == ModalType::NewFile || type == ModalType::NewFolder) && (!current_ || current_->path.empty())) {
            toast_ = {"Open a drive first", theme::amber, 3}; return;
        }
        if (type == ModalType::DeleteConfirm && !CanDeleteSelected()) return;
        modal_ = type; modalInput_.value.clear(); modalInput_.active = true;
        if (type == ModalType::Rename && selected_) modalInput_.value = selected_->name;
    }

    void PerformModal() {
        if (!current_ || current_->path.empty()) return;
        bool refreshAfter = modal_ != ModalType::DeleteConfirm;
        std::error_code ec;
        fs::path target;
        switch (modal_) {
            case ModalType::NewFile:
                target = current_->path / Widen(modalInput_.value);
                if (modalInput_.value.empty() || fs::exists(target)) { toast_ = {"Choose a unique file name", theme::danger, 3}; return; }
                { std::ofstream f(target); if (!f) { toast_ = {"Could not create file", theme::danger, 3}; return; } }
                toast_ = {"File created", theme::lime, 3}; break;
            case ModalType::NewFolder:
                target = current_->path / Widen(modalInput_.value);
                if (modalInput_.value.empty() || !fs::create_directory(target, ec)) { toast_ = {"Could not create folder", theme::danger, 3}; return; }
                toast_ = {"Folder created", theme::lime, 3}; break;
            case ModalType::Rename:
                if (!selected_ || modalInput_.value.empty()) return;
                target = NodePath(selected_).parent_path() / Widen(modalInput_.value);
                fs::rename(NodePath(selected_), target, ec);
                if (ec) { toast_ = {"Couldn't rename: " + ec.message(), theme::danger, 4}; return; }
                toast_ = {"Renamed", theme::lime, 3}; break;
            case ModalType::DeleteConfirm:
                if (!selected_) return;
                BeginDelete();
                return;
            default: return;
        }
        modal_ = ModalType::None;
        if (refreshAfter) StartScan(current_->path.root_path());
    }

    bool CanDeleteSelected() const {
        if (!selected_ || selected_ == tree_.get()) return false;
        fs::path path = NodePath(selected_);
        return !path.empty() && path != path.root_path();
    }

    void BeginDelete() {
        deletingNode_ = selected_;
        fs::path path = NodePath(deletingNode_);
        deleteInProgress_ = true;
        modal_ = ModalType::None;
        toast_ = {"Deleting...", theme::amber, 3600};
        deleteFuture_ = std::async(std::launch::async, [path] { return DeletePath(path); });
    }

    void PollDelete() {
        if (!deleteInProgress_ || !deleteFuture_.valid()) return;
        if (deleteFuture_.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return;
        DeleteResult result = deleteFuture_.get();
        deleteInProgress_ = false;
        if (result.success) {
            RemoveNode(deletingNode_);
            toast_ = {"Deleted", theme::danger, 3};
        } else {
            toast_ = {"Delete failed: " + result.error, theme::danger, 5};
        }
        deletingNode_ = nullptr;
    }

    void RemoveNode(Node* victim) {
        if (!victim || !victim->parent) return;
        Node* parent = victim->parent;
        uint64_t removedSize = victim->size;
        uint64_t removedFiles = victim->fileCount;
        uint64_t removedFolders = victim->folderCount + (victim->directory ? 1 : 0);
        bool wasCurrent = current_ == victim;
        if (wasCurrent) current_ = parent;
        if (selected_ == victim) selected_ = parent;
        for (Node* n = parent; n; n = n->parent) {
            n->size = n->size > removedSize ? n->size - removedSize : 0;
            n->fileCount = n->fileCount > removedFiles ? n->fileCount - removedFiles : 0;
            n->folderCount = n->folderCount > removedFolders ? n->folderCount - removedFolders : 0;
        }
        std::erase_if(parent->children, [victim](const auto& child) { return child.get() == victim; });
        cachedCurrent_ = nullptr;
        tiles_.clear();
        tilesDirty_ = true;
    }

    std::vector<Node*> VisibleChildren() {
        std::vector<Node*> out;
        if (!current_) return out;
        auto q = Lower(search_.value);
        for (auto& c : current_->children) if (q.empty() || Lower(c->name).find(q) != std::string::npos) out.push_back(c.get());
        return out;
    }

    void DrawBackdrop(int w, int h) {
        ClearBackground(theme::bg);
        for (int x = 0; x < w; x += 48) DrawLine(x, 0, x, h, Color{12, 23, 39, 100});
        for (int y = 0; y < h; y += 48) DrawLine(0, y, w, y, Color{12, 23, 39, 100});
        for (int y = 3; y < h; y += 5) DrawLine(0, y, w, y, Color{0, 0, 0, 18});
        float t = static_cast<float>(GetTime());
        for (int i = 0; i < 22; ++i) {
            float x = std::fmod(i * 173.0f + t * (9 + i % 4), static_cast<float>(w));
            float y = std::fmod(i * 97.0f + std::sin(t + i) * 22 + h, static_cast<float>(h));
            DrawCircleV({x, y}, 1.4f, i % 3 ? WithAlpha(theme::cyan, 55) : WithAlpha(theme::magenta, 70));
        }
    }

    void Draw() {
        int w = GetScreenWidth(), h = GetScreenHeight();
        DrawBackdrop(w, h);
        DrawTopbar({0, 0, static_cast<float>(w), 72});
        float bottom = 34;
        Rectangle sidebar{0, 72, 244, h - 72 - bottom};
        Rectangle inspector{static_cast<float>(w - 326), 72, 326, h - 72 - bottom};
        Rectangle content{244, 72, static_cast<float>(w - 244 - 326), h - 72 - bottom};
        DrawSidebar(sidebar);
        DrawContent(content);
        DrawInspector(inspector);
        DrawStatus({0, static_cast<float>(h) - bottom, static_cast<float>(w), bottom});
        if (modal_ != ModalType::None) DrawModal(w, h);
        if (toast_.life > 0) DrawToast(w, h);
    }

    void DrawTopbar(Rectangle r) {
        DrawRectangleRec(r, Color{7, 10, 20, 252});
        DrawLine(0, static_cast<int>(r.height - 1), GetScreenWidth(), static_cast<int>(r.height - 1), theme::edge);
        DrawRectangle(20, 18, 35, 35, WithAlpha(theme::cyan, 28));
        DrawRectangleLinesEx({20, 18, 35, 35}, 1, theme::cyan);
        DrawLineEx({25, 43}, {33, 27}, 2, theme::magenta); DrawLineEx({33, 27}, {41, 43}, 2, theme::cyan); DrawLineEx({41, 43}, {50, 25}, 2, theme::magenta);
        Label("WIN2", 68, 24, 22, theme::text); Label("STAT", 122, 24, 22, theme::cyan);
        DrawLineEx({68, 51}, {173, 51}, 1, WithAlpha(theme::magenta, 150));

        Rectangle searchR{GetScreenWidth() / 2.0f - 190, 17, 380, 39};
        search_.Draw(searchR, "Search", false);
        Label("/", searchR.x + searchR.width - 23, searchR.y + 11, 15, theme::muted);

        float x = GetScreenWidth() - 292.0f;
        if (Button({x, 17, 84, 39}, view_ == ViewMode::Map ? "MAP" : "LIST", theme::violet)) view_ = view_ == ViewMode::Map ? ViewMode::List : ViewMode::Map;
        if (Button({x + 94, 17, 84, 39}, "+ NEW", theme::cyan, true)) OpenModal(ModalType::NewFile);
        if (Button({x + 188, 17, 84, 39}, "SCAN", theme::magenta)) Rescan();
    }

    void DrawSidebar(Rectangle r) {
        DrawRectangleRec(r, theme::panel);
        DrawLine(static_cast<int>(r.x + r.width - 1), static_cast<int>(r.y), static_cast<int>(r.x + r.width - 1), static_cast<int>(r.y + r.height), theme::edge);
        Label("VOLUMES", 20, r.y + 20, 12, theme::muted);
        float y = r.y + 46;
        Rectangle allRow{12, y, 220, 40};
        bool thisPcActive = allVolumes_ && (!current_ || current_ == tree_.get());
        if (thisPcActive) { DrawRectangleRec(allRow, WithAlpha(theme::magenta, 18)); DrawRectangle(static_cast<int>(allRow.x), static_cast<int>(allRow.y), 2, static_cast<int>(allRow.height), theme::magenta); }
        if (Contains(allRow, GetMousePosition())) DrawRectangleRec(allRow, WithAlpha(theme::text, 8));
        DrawRectangleLinesEx({25, y + 12, 14, 12}, 1, thisPcActive ? theme::magenta : theme::muted);
        Label("THIS PC", 50, y + 10, 14, thisPcActive ? theme::magenta : theme::muted);
        if (Contains(allRow, GetMousePosition()) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) ShowThisPc();
        y += 46;
        for (auto& drive : drives_) {
            bool active = current_ && !current_->path.empty() && current_->path.root_path() == drive.root_path();
            if (!current_ && !allVolumes_) active = rootPath_.root_path() == drive.root_path();
            Rectangle row{12, y, 220, 52};
            if (active) { DrawRectangleRec(row, WithAlpha(theme::cyan, 18)); DrawRectangle(static_cast<int>(row.x), static_cast<int>(row.y), 2, static_cast<int>(row.height), theme::cyan); }
            bool hover = Contains(row, GetMousePosition());
            if (hover) DrawRectangleRec(row, WithAlpha(theme::text, 8));
            DrawRectangleLinesEx({25, y + 15, 16, 13}, 1, active ? theme::cyan : theme::muted);
            DrawLine(28, static_cast<int>(y + 31), 38, static_cast<int>(y + 31), active ? theme::cyan : theme::muted);
            Label(PathText(drive), 55, y + 10, 16, active ? theme::text : theme::muted);
            ULARGE_INTEGER freeBytes{}, totalBytes{};
            if (GetDiskFreeSpaceExW(drive.c_str(), &freeBytes, &totalBytes, nullptr) && totalBytes.QuadPart) {
                float used = 1.0f - static_cast<float>(static_cast<double>(freeBytes.QuadPart) / static_cast<double>(totalBytes.QuadPart));
                DrawRectangle(55, static_cast<int>(y + 34), 152, 3, theme::edge);
                DrawRectangle(55, static_cast<int>(y + 34), static_cast<int>(152 * used), 3, active ? theme::cyan : theme::violet);
            }
            if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) ShowDrive(drive);
            y += 58;
        }

        y += 12; Label("FOLDERS", 20, y, 12, theme::muted); y += 30;
        if (tree_) DrawTreeRow(tree_.get(), y, 0);
    }

    void DrawTreeRow(Node* n, float& y, int depth) {
        if (!n || y > GetScreenHeight() - 60 || depth > 5) return;
        bool ancestor = current_ && current_->path.native().rfind(n->path.native(), 0) == 0;
        bool current = n == current_;
        Rectangle row{8.0f + depth * 13, y, 226.0f - depth * 13, 27};
        bool hover = Contains(row, GetMousePosition());
        if (current) DrawRectangleRec(row, WithAlpha(theme::cyan, 20)); else if (hover) DrawRectangleRec(row, WithAlpha(theme::text, 8));
        Label(ancestor && !n->children.empty() ? "v" : ">", row.x + 5, y + 7, 11, current ? theme::cyan : theme::muted);
        Label(Elide(n->name, row.width - 34, 14), row.x + 21, y + 5, 14, current ? theme::text : theme::muted);
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) Navigate(n);
        y += 28;
        if (ancestor) {
            int shown = 0;
            for (auto& c : n->children) if (c->directory && (++shown <= 8 || c.get() == current_)) DrawTreeRow(c.get(), y, depth + 1);
        }
    }

    void DrawContent(Rectangle r) {
        DrawRectangleRec(r, Color{7, 10, 19, 242});
        DrawBreadcrumbs({r.x, r.y, r.width, 60});
        Rectangle body{r.x + 14, r.y + 72, r.width - 28, r.height - 86};
        if (scanner_.Progress().running) DrawScanning(body);
        else if (!current_) DrawEmpty(body);
        else if (view_ == ViewMode::Map) DrawMap(body);
        else DrawList(body);
    }

    void DrawBreadcrumbs(Rectangle r) {
        DrawLine(static_cast<int>(r.x), static_cast<int>(r.y + r.height), static_cast<int>(r.x + r.width), static_cast<int>(r.y + r.height), theme::edge);
        if (current_ && current_ != tree_.get() && Button({r.x + 14, r.y + 13, 38, 34}, "<", theme::cyan)) NavigateUp();
        float x = r.x + (current_ != tree_.get() ? 62 : 18);
        std::string sector = current_ ? (current_->path.empty() ? current_->name : PathText(current_->path)) : (allVolumes_ ? "THIS PC" : PathText(rootPath_));
        Label(Elide(sector, r.width - 280, 16), x, r.y + 21, 16, theme::text);
        if (current_) {
            auto stat = FormatBytes(current_->size) + "   " + std::to_string(current_->fileCount) + " files";
            auto sw = MeasureTextEx(UiFont(), stat.c_str(), 13, UiSpacing(13)).x;
            Label(stat, r.x + r.width - sw - 18, r.y + 22, 13, theme::muted);
        }
    }

    void DrawScanning(Rectangle r) {
        auto& p = scanner_.Progress();
        float cx = r.x + r.width / 2, cy = r.y + r.height / 2 - 40;
        float time = static_cast<float>(GetTime());
        for (int i = 0; i < 4; ++i) DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), 33 + i * 12 + std::sin(time * 2 + i) * 3, WithAlpha(i % 2 ? theme::magenta : theme::cyan, static_cast<unsigned char>(100 - i * 18)));
        DrawCircleSector({cx, cy}, 26, time * 140, time * 140 + 74, 24, WithAlpha(theme::cyan, 100));
        Label("SCANNING", cx - 51, cy + 70, 18, theme::text);
        auto stats = std::to_string(p.files.load()) + " files   " + FormatBytes(p.bytes.load());
        auto sw = MeasureTextEx(UiFont(), stats.c_str(), 14, UiSpacing(14)).x;
        Label(stats, cx - sw / 2, cy + 99, 14, theme::cyan);
        std::string path;
        { std::scoped_lock lock(p.pathMutex); path = p.currentPath; }
        path = Elide(path, r.width * .72f, 13);
        auto pw = MeasureTextEx(UiFont(), path.c_str(), 13, UiSpacing(13)).x;
        Label(path, cx - pw / 2, cy + 128, 13, theme::muted);
        float sweep = std::fmod(time * 160, r.width);
        DrawRectangleGradientH(static_cast<int>(r.x), static_cast<int>(r.y + r.height - 6), static_cast<int>(r.width), 2, theme::magenta, theme::cyan);
        DrawRectangle(static_cast<int>(r.x + sweep - 24), static_cast<int>(r.y + r.height - 9), 48, 8, WithAlpha(theme::cyan, 70));
        if (Button({cx - 48, cy + 158, 96, 35}, "CANCEL", theme::danger)) p.cancel = true;
    }

    void DrawEmpty(Rectangle r) {
        Label("No files", r.x + r.width / 2 - 34, r.y + r.height / 2, 16, theme::muted);
    }

    void DrawMap(Rectangle r) {
        auto visible = VisibleChildren();
        if (visible.empty()) { Label(search_.value.empty() ? "No files" : "No results", r.x + 24, r.y + 26, 16, theme::muted); return; }
        if (tilesDirty_ || cachedSearch_ != search_.value || cachedCurrent_ != current_) {
            tiles_.clear();
            BuildTiles(visible, r, 0, tiles_);
            tilesDirty_ = false; cachedSearch_ = search_.value; cachedCurrent_ = current_;
        }
        Vector2 mouse = GetMousePosition();
        Node* hovered = nullptr;
        int bestDepth = -1;
        for (auto& t : tiles_) if (Contains(t.rect, mouse) && t.depth >= bestDepth) { hovered = t.node; bestDepth = t.depth; }
        for (auto& t : tiles_) {
            Color base = KindColor(t.node->kind);
            bool hot = hovered == t.node;
            float shade = 0.08f + (t.depth % 3) * .025f;
            DrawRectangleRec(t.rect, Mix(theme::panel2, base, hot ? .25f : shade));
            if (t.rect.width > 5 && t.rect.height > 5) DrawRectangleLinesEx(t.rect, hot ? 2.0f : 1.0f, WithAlpha(base, static_cast<unsigned char>(hot ? 230 : 85)));
            if (t.rect.width > 56 && t.rect.height > 31) {
                DrawRectangle(static_cast<int>(t.rect.x + 6), static_cast<int>(t.rect.y + 7), 4, 4, base);
                Label(Elide(t.node->name, t.rect.width - 21, t.depth ? 11.0f : 13.0f), t.rect.x + 15, t.rect.y + 4, t.depth ? 11.0f : 13.0f, hot ? theme::text : WithAlpha(theme::text, 205));
            }
            if (t.rect.width > 70 && t.rect.height > 55 && t.depth == 0)
                Label(FormatBytes(t.node->size), t.rect.x + 8, t.rect.y + t.rect.height - 20, 12, WithAlpha(base, 210));
        }
        if (hovered && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) Select(hovered);
        if (hovered && IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && GetTime() - lastClick_ < .34) { if (hovered->directory) Navigate(hovered); else OpenExternal(NodePath(hovered)); }
        if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) lastClick_ = GetTime();
        if (hovered) DrawHoverCard(hovered, mouse);
    }

    void DrawHoverCard(Node* n, Vector2 mouse) {
        Rectangle card{mouse.x + 15, mouse.y + 15, 210, 58};
        if (card.x + card.width > GetScreenWidth() - 330) card.x = mouse.x - card.width - 12;
        FillRound(card, .12f, Color{6, 10, 20, 245}); StrokeRound(card, .12f, KindColor(n->kind));
        Label(Elide(n->name, 186, 14), card.x + 12, card.y + 10, 14, theme::text);
        Label(FormatBytes(n->size) + "   " + KindName(n->kind), card.x + 12, card.y + 33, 12, KindColor(n->kind));
    }

    void DrawList(Rectangle r) {
        auto items = VisibleChildren();
        int wheel = static_cast<int>(GetMouseWheelMove());
        if (Contains(r, GetMousePosition())) scroll_ = std::clamp(scroll_ - wheel * 3, 0, std::max(0, static_cast<int>(items.size()) - 1));
        Label("NAME", r.x + 14, r.y + 8, 11, theme::muted); Label("TYPE", r.x + r.width - 210, r.y + 8, 11, theme::muted); Label("SIZE", r.x + r.width - 92, r.y + 8, 11, theme::muted);
        DrawLine(static_cast<int>(r.x), static_cast<int>(r.y + 29), static_cast<int>(r.x + r.width), static_cast<int>(r.y + 29), theme::edge);
        float y = r.y + 34;
        for (size_t i = static_cast<size_t>(scroll_); i < items.size() && y + 42 < r.y + r.height; ++i) {
            auto& n = items[i]; Rectangle row{r.x, y, r.width, 42}; bool hover = Contains(row, GetMousePosition()); bool sel = n == selected_;
            if (sel) DrawRectangleRec(row, WithAlpha(theme::cyan, 20)); else if (hover) DrawRectangleRec(row, WithAlpha(theme::text, 8));
            DrawCircle(static_cast<int>(r.x + 16), static_cast<int>(y + 20), 4, KindColor(n->kind));
            Label(Elide(n->name, r.width - 310, 15), r.x + 30, y + 11, 15, sel ? theme::text : WithAlpha(theme::text, 220));
            Label(KindName(n->kind), r.x + r.width - 210, y + 12, 12, KindColor(n->kind));
            auto sz = FormatBytes(n->size); auto sw = MeasureTextEx(UiFont(), sz.c_str(), 13, UiSpacing(13)).x;
            Label(sz, r.x + r.width - sw - 12, y + 11, 13, theme::muted);
            DrawLine(static_cast<int>(r.x), static_cast<int>(y + 41), static_cast<int>(r.x + r.width), static_cast<int>(y + 41), WithAlpha(theme::edge, 120));
            if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                Select(n); if (GetTime() - lastClick_ < .34) { if (n->directory) Navigate(n); else OpenExternal(NodePath(n)); } lastClick_ = GetTime();
            }
            y += 43;
        }
    }

    void DrawInspector(Rectangle r) {
        DrawRectangleRec(r, theme::panel);
        DrawLine(static_cast<int>(r.x), static_cast<int>(r.y), static_cast<int>(r.x), static_cast<int>(r.y + r.height), theme::edge);
        float x = r.x + 20, y = r.y + 20;
        if (!selected_) { Label("Select a file", x, y, 14, theme::muted); return; }
        Color accent = KindColor(selected_->kind);
        FillRound({x, y, 48, 48}, .18f, WithAlpha(accent, 24)); StrokeRound({x, y, 48, 48}, .18f, accent);
        Label(selected_->directory ? "DIR" : Narrow(NodePath(selected_).extension().wstring()).substr(0, 4), x + 9, y + 17, 12, accent);
        Label(Elide(selected_->name, r.width - 96, 17), x + 62, y + 4, 17, theme::text);
        Label(KindName(selected_->kind), x + 62, y + 29, 11, accent); y += 68;
        Label("SIZE", x, y, 10, theme::muted); Label(FormatBytes(selected_->size), x, y + 17, 20, theme::text);
        if (selected_->directory) { Label("CONTENTS", x + 156, y, 10, theme::muted); Label(std::to_string(selected_->fileCount) + " files", x + 156, y + 19, 15, theme::text); }
        y += 58; Label("PATH", x, y, 10, theme::muted); y += 17;
        Label(Elide(PathText(NodePath(selected_)), r.width - 40, 12), x, y, 12, theme::muted); y += 36;
        float bw = (r.width - 52) / 3;
        if (Button({x, y, bw, 34}, "OPEN", accent)) selected_->directory ? Navigate(selected_) : OpenExternal(NodePath(selected_));
        if (Button({x + bw + 6, y, bw, 34}, "RENAME", theme::violet)) OpenModal(ModalType::Rename);
        if (CanDeleteSelected() && Button({x + (bw + 6) * 2, y, bw, 34}, "DELETE", theme::danger)) OpenModal(ModalType::DeleteConfirm);
        y += 51;
        if (selected_->directory) {
            Label("BY TYPE", x, y, 10, theme::muted); y += 24;
            std::unordered_map<Kind, uint64_t> sums;
            for (auto& c : selected_->children) sums[c->kind] += c->size;
            for (auto kind : {Kind::Folder, Kind::Video, Kind::Image, Kind::Code, Kind::Archive, Kind::Document, Kind::Other}) {
                auto amount = sums[kind]; if (!amount || selected_->size == 0) continue;
                float ratio = static_cast<float>(static_cast<double>(amount) / static_cast<double>(selected_->size));
                Label(KindName(kind), x, y, 11, KindColor(kind)); Label(FormatBytes(amount), x + 185, y, 11, theme::muted);
                DrawRectangle(static_cast<int>(x), static_cast<int>(y + 17), static_cast<int>(r.width - 40), 4, theme::edge);
                DrawRectangle(static_cast<int>(x), static_cast<int>(y + 17), static_cast<int>((r.width - 40) * ratio), 4, KindColor(kind)); y += 36;
            }
        } else if (editorOpen_) {
            Label(editorDirty_ ? "EDITING   UNSAVED" : "EDITING", x, y, 10, editorDirty_ ? theme::amber : theme::muted); y += 20;
            Rectangle edit{x, y, r.width - 40, r.y + r.height - y - 58};
            DrawEditor(edit);
            if (Button({x, r.y + r.height - 47, r.width - 40, 34}, editorDirty_ ? "SAVE" : "SAVED", theme::lime, editorDirty_)) SaveEditor();
        } else {
            Rectangle note{x, y, r.width - 40, 72}; FillRound(note, .08f, theme::panel2); StrokeRound(note, .08f, theme::edge);
            Label("No preview", x + 12, y + 14, 13, theme::muted);
            Label("Open to view", x + 12, y + 39, 12, theme::muted);
        }
    }

    void DrawEditor(Rectangle r) {
        FillRound(r, .04f, Color{5, 8, 16, 255}); StrokeRound(r, .04f, editorFocused_ ? theme::cyan : theme::edge);
        if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            editorFocused_ = Contains(r, GetMousePosition());
            if (editorFocused_) {
                Vector2 m = GetMousePosition();
                int clickedLine = editorScroll_ + std::max(0, static_cast<int>((m.y - r.y - 7) / 17.0f));
                size_t start = 0;
                for (int i = 0; i < clickedLine && start < editorText_.size(); ++i) { auto nl = editorText_.find('\n', start); start = nl == std::string::npos ? editorText_.size() : nl + 1; }
                size_t end = editorText_.find('\n', start); if (end == std::string::npos) end = editorText_.size();
                size_t col = static_cast<size_t>(std::max(0.0f, (m.x - r.x - 39) / 7.8f));
                editorCaret_ = std::min(start + col, end);
            }
        }
        BeginScissorMode(static_cast<int>(r.x + 1), static_cast<int>(r.y + 1), static_cast<int>(r.width - 2), static_cast<int>(r.height - 2));
        const float lineH = 17, fontSize = 13;
        int totalLines = 1 + static_cast<int>(std::count(editorText_.begin(), editorText_.end(), '\n'));
        if (Contains(r, GetMousePosition())) editorScroll_ = std::clamp(editorScroll_ - static_cast<int>(GetMouseWheelMove() * 3), 0, std::max(0, totalLines - static_cast<int>(r.height / lineH) + 2));
        size_t caretLine = static_cast<size_t>(std::count(editorText_.begin(), editorText_.begin() + static_cast<std::ptrdiff_t>(std::min(editorCaret_, editorText_.size())), '\n'));
        size_t caretStart = editorText_.rfind('\n', editorCaret_ ? editorCaret_ - 1 : 0);
        caretStart = caretStart == std::string::npos ? 0 : caretStart + 1;
        std::string caretPrefix = editorText_.substr(caretStart, editorCaret_ - caretStart);
        std::istringstream ss(editorText_); std::string line; int lineNo = 0; float y = r.y + 7;
        while (std::getline(ss, line)) {
            if (lineNo++ < editorScroll_) continue;
            MonoLabel(std::to_string(lineNo), r.x + 8, y, fontSize, WithAlpha(theme::muted, 120));
            MonoLabel(line, r.x + 39, y, fontSize, WithAlpha(theme::text, 220)); y += lineH;
            if (y > r.y + r.height - lineH) break;
        }
        if (editorText_.empty()) Label("Start typing...", r.x + 39, r.y + 8, 13, theme::muted);
        if (editorFocused_ && std::fmod(GetTime(), 1.0) < .55) {
            float caretY = r.y + 7 + (static_cast<float>(caretLine) - editorScroll_) * lineH;
            float caretX = r.x + 39 + MeasureTextEx(MonoFont(), caretPrefix.c_str(), fontSize, 0).x;
            if (caretY >= r.y + 4 && caretY < r.y + r.height - lineH) DrawLineEx({caretX, caretY}, {caretX, caretY + lineH - 2}, 1.4f, theme::cyan);
        }
        EndScissorMode();
    }

    void DrawStatus(Rectangle r) {
        DrawRectangleRec(r, Color{5, 9, 18, 255}); DrawLine(0, static_cast<int>(r.y), GetScreenWidth(), static_cast<int>(r.y), theme::edge);
        bool scan = scanner_.Progress().running;
        Color statusColor = deleteInProgress_ ? theme::danger : (scan ? theme::amber : theme::lime);
        DrawCircle(16, static_cast<int>(r.y + 17), 4, statusColor);
        Label(deleteInProgress_ ? "Deleting" : (scan ? "Scanning" : "Ready"), 27, r.y + 10, 12, statusColor);
        if (tree_) {
            auto mapped = FormatBytes(tree_->size) + "   " + std::to_string(static_cast<int>(std::round(lastScanSeconds_))) + "s";
            auto width = MeasureTextEx(UiFont(), mapped.c_str(), 12, UiSpacing(12)).x;
            Label(mapped, r.width / 2 - width / 2, r.y + 10, 12, theme::muted);
        }
    }

    void DrawModal(int w, int h) {
        DrawRectangle(0, 0, w, h, Color{1, 2, 7, 238});
        Rectangle box{w / 2.0f - 220, h / 2.0f - 115, 440, 230};
        FillRound({box.x + 8, box.y + 9, box.width, box.height}, .08f, Color{0, 0, 0, 190});
        FillRound(box, .08f, Color{7, 11, 22, 255});
        StrokeRound(box, .08f, modal_ == ModalType::DeleteConfirm ? theme::danger : theme::cyan, 1.5f);
        std::string title, desc;
        switch (modal_) {
            case ModalType::NewFile: title = "NEW FILE"; desc = "Include the file extension."; break;
            case ModalType::NewFolder: title = "NEW FOLDER"; desc = "Choose a folder name."; break;
            case ModalType::Rename: title = "RENAME"; desc = selected_ ? selected_->name : ""; break;
            case ModalType::DeleteConfirm: title = "DELETE PERMANENTLY?"; desc = selected_ ? selected_->name : ""; break;
            default: break;
        }
        Label(title, box.x + 24, box.y + 23, 18, modal_ == ModalType::DeleteConfirm ? theme::danger : theme::text);
        Label(Elide(desc, box.width - 48, 13), box.x + 24, box.y + 55, 13, theme::muted);
        bool submit = false;
        if (modal_ != ModalType::DeleteConfirm) submit = modalInput_.Draw({box.x + 24, box.y + 88, box.width - 48, 42}, "Name", true);
        else Label("This cannot be undone.", box.x + 24, box.y + 94, 12, theme::danger);
        if (Button({box.x + 24, box.y + 166, 118, 38}, modal_ == ModalType::DeleteConfirm ? "DELETE" : "CREATE", modal_ == ModalType::DeleteConfirm ? theme::danger : theme::cyan, true) || submit) PerformModal();
        if (modal_ != ModalType::DeleteConfirm && Button({box.x + 151, box.y + 166, 118, 38}, modal_ == ModalType::NewFile ? "FOLDER" : "CANCEL", theme::violet)) {
            if (modal_ == ModalType::NewFile) modal_ = ModalType::NewFolder; else modal_ = ModalType::None;
        }
        if (Button({box.x + box.width - 142, box.y + 166, 118, 38}, "CANCEL", theme::muted)) modal_ = ModalType::None;
        if (IsKeyPressed(KEY_ESCAPE)) modal_ = ModalType::None;
    }

    void DrawToast(int w, int h) {
        auto tw = MeasureTextEx(UiFont(), toast_.text.c_str(), 14, UiSpacing(14)).x;
        Rectangle r{w / 2.0f - tw / 2 - 20, h - 82.0f, tw + 40, 36};
        FillRound(r, .25f, Color{8, 14, 26, 245}); StrokeRound(r, .25f, toast_.color);
        DrawCircle(static_cast<int>(r.x + 14), static_cast<int>(r.y + 18), 3, toast_.color);
        Label(toast_.text, r.x + 24, r.y + 10, 14, theme::text);
    }

    Scanner scanner_;
    fs::path rootPath_;
    std::optional<fs::path> pendingVolume_;
    std::vector<fs::path> drives_;
    std::unique_ptr<Node> tree_;
    Node* current_ = nullptr;
    Node* selected_ = nullptr;
    Node* cachedCurrent_ = nullptr;
    std::vector<Tile> tiles_;
    bool tilesDirty_ = true;
    std::string cachedSearch_;
    TextField search_, modalInput_;
    ViewMode view_ = ViewMode::Map;
    ModalType modal_ = ModalType::None;
    Toast toast_;
    int scroll_ = 0;
    double lastClick_ = -1;
    bool editorOpen_ = false, editorDirty_ = false, editorFocused_ = false;
    bool allVolumes_ = false;
    bool deleteInProgress_ = false;
    Node* deletingNode_ = nullptr;
    std::future<DeleteResult> deleteFuture_;
    std::chrono::steady_clock::time_point scanStart_{};
    double lastScanSeconds_ = 0;
    std::string editorText_;
    size_t editorCaret_ = 0;
    int editorScroll_ = 0;
};

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    fs::path initial;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) initial = argv[1];
    if (argv) LocalFree(argv);
    App app(initial);
    app.Run();
    return 0;
}

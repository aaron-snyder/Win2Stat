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
#include <functional>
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

// Drawing and hit testing share the same clip, including nested scroll panes.
static bool gUiEnabled = true;
static std::vector<Rectangle> gClips;
static bool UiHit(Rectangle r) {
    return gUiEnabled && Contains(r, GetMousePosition()) &&
        (gClips.empty() || Contains(gClips.back(), GetMousePosition()));
}
static void BeginClip(Rectangle r) {
    if (!gClips.empty()) r = GetCollisionRec(r, gClips.back());
    gClips.push_back(r);
    BeginScissorMode(static_cast<int>(r.x), static_cast<int>(r.y), static_cast<int>(r.width), static_cast<int>(r.height));
}
static void EndClip() {
    gClips.pop_back();
    EndScissorMode();
    if (!gClips.empty()) {
        auto r = gClips.back();
        BeginScissorMode(static_cast<int>(r.x), static_cast<int>(r.y), static_cast<int>(r.width), static_cast<int>(r.height));
    }
}
static bool ControlDown() { return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL); }
static bool ShiftDown() { return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); }

struct ScrollState { float offset = 0, grab = 0; bool dragging = false; };
static float MaxScroll(float content, float viewport) { return std::max(0.0f, content - viewport); }
static void ScrollPane(Rectangle r, float contentHeight, ScrollState& state, float wheelStep = 42, bool horizontal = false) {
    float extent = horizontal ? r.width : r.height;
    float origin = horizontal ? r.x : r.y;
    float mouse = horizontal ? static_cast<float>(GetMouseX()) : static_cast<float>(GetMouseY());
    float maximum = MaxScroll(contentHeight, extent);
    if (gUiEnabled && UiHit(r) && !horizontal && !ShiftDown()) state.offset -= GetMouseWheelMoveV().y * wheelStep;
    state.offset = std::clamp(state.offset, 0.0f, maximum);
    if (!IsMouseButtonDown(MOUSE_LEFT_BUTTON) || !gUiEnabled) state.dragging = false;
    if (maximum == 0 || extent <= 0) { state.dragging = false; return; }
    Rectangle track = horizontal ? Rectangle{r.x, r.y + r.height - 10, r.width, 8} : Rectangle{r.x + r.width - 10, r.y, 8, r.height};
    float thumbHeight = std::min(extent, std::max(24.0f, extent * extent / contentHeight));
    float travel = extent - thumbHeight;
    float position = origin + travel * state.offset / maximum;
    Rectangle thumb = horizontal ? Rectangle{position, track.y, thumbHeight, 8} : Rectangle{track.x, position, 8, thumbHeight};
    if (UiHit(track) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
        state.grab = Contains(thumb, GetMousePosition()) ? mouse - position : thumbHeight / 2;
        state.dragging = true;
    }
    if (state.dragging && travel > 0) {
        state.offset = std::clamp((mouse - origin - state.grab) / travel * maximum, 0.0f, maximum);
        if (horizontal) thumb.x = origin + travel * state.offset / maximum;
        else thumb.y = origin + travel * state.offset / maximum;
    }
    DrawRectangleRec(track, theme::edge);
    DrawRectangleRec(thumb, state.dragging || UiHit(track) ? theme::cyan : theme::muted);
}

static size_t PreviousCharacter(const std::string& text, size_t at) {
    if (at == 0) return 0;
    do { --at; } while (at > 0 && (static_cast<unsigned char>(text[at]) & 0xc0) == 0x80);
    return at;
}
static size_t NextCharacter(const std::string& text, size_t at) {
    if (at >= text.size()) return text.size();
    do { ++at; } while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xc0) == 0x80);
    return at;
}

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
    if (maxWidth <= 0) return {};
    if (MeasureTextEx(UiFont(), s.c_str(), size, UiSpacing(size)).x <= maxWidth) return s;
    std::string out = s;
    while (!out.empty() && MeasureTextEx(UiFont(), (out + "...").c_str(), size, UiSpacing(size)).x > maxWidth) out.resize(PreviousCharacter(out, out.size()));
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
                    volume->parent = tree.get();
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
        if (gUiEnabled && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) active = UiHit(r);
        bool submit = false;
        if (active && gUiEnabled) {
            int c;
            while ((c = GetCharPressed()) > 0) if (c >= 32 && value.size() < 2048 && !ControlDown()) {
                int length = 0; const char* utf8 = CodepointToUTF8(c, &length); value.append(utf8, length);
            }
            if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !value.empty()) value.resize(PreviousCharacter(value, value.size()));
            if (ControlDown() && IsKeyPressed(KEY_A)) value.clear();
            if (ControlDown() && IsKeyPressed(KEY_V)) {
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

static bool Button(Rectangle r, const std::string& text, Color accent = theme::cyan, bool filled = false, bool enabled = true) {
    bool hover = enabled && UiHit(r);
    Color bg = filled ? WithAlpha(accent, hover ? 65 : 38) : (hover ? Color{19, 29, 48, 255} : theme::panel2);
    FillRound(r, .22f, bg);
    StrokeRound(r, .22f, hover ? accent : theme::edge, 1);
    auto sz = MeasureTextEx(UiFont(), text.c_str(), 15, UiSpacing(15));
    Label(text, r.x + (r.width - sz.x) / 2, r.y + (r.height - 15) / 2, 15, !enabled ? theme::muted : hover ? accent : theme::text);
    return hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
}

enum class ModalType { None, NewFile, NewFolder, Rename, DeleteConfirm, Unsaved };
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

static std::string WindowsError() { return std::system_category().message(static_cast<int>(GetLastError())); }

static bool ValidItemName(const std::string& name) {
    if (name.empty() || name == "." || name == ".." || name.back() == '.' || name.back() == ' ') return false;
    if (name.find_first_of("<>:\"/\\|?*") != std::string::npos) return false;
    for (unsigned char c : name) if (c < 32) return false;
    auto stem = Lower(name.substr(0, name.find('.')));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || stem == "conin$" || stem == "conout$") return false;
    if (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '1' && stem[3] <= '9') return false;
    return Widen(name).size() <= 255;
}

static bool CreateEmptyFile(const fs::path& path, std::string& error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { error = WindowsError(); return false; }
    CloseHandle(file);
    return true;
}

// Replace only after the entire new buffer reaches disk. Failed saves leave the original intact.
static bool SaveFile(const fs::path& path, const std::string& text, std::string& error) {
    static unsigned sequence = 0;
    fs::path temporary;
    HANDLE file = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 100; ++attempt) {
        temporary = path.parent_path() / (L".win2stat-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++sequence) + L".tmp");
        file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS) break;
    }
    if (file == INVALID_HANDLE_VALUE) { error = WindowsError(); return false; }
    DWORD written = 0;
    bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size() && FlushFileBuffers(file);
    if (!ok) error = WindowsError();
    CloseHandle(file);
    if (ok && !ReplaceFileW(path.c_str(), temporary.c_str(), nullptr, 0, nullptr, nullptr)) { ok = false; error = WindowsError(); }
    if (!ok) { std::error_code ignored; fs::remove(temporary, ignored); }
    return ok;
}

struct WindowSize { int width, height; };
static WindowSize StartupSize(int availableWidth, int availableHeight) {
    return {std::max(1, std::min(1280, availableWidth * 9 / 10)), std::max(1, std::min(800, availableHeight * 9 / 10))};
}

class App {
    friend struct AppTests;
public:
    explicit App(fs::path initialPath = {}) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        // Windows already supplies physical client pixels for a DPI-aware process.
        // GLFW's HIGHDPI flag scales the requested size again and can exceed the desktop.
        SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT | FLAG_WINDOW_HIDDEN);
        InitWindow(800, 480, "Win2Stat");
        HWND window = static_cast<HWND>(GetWindowHandle());
        POINT cursor{}; GetCursorPos(&cursor);
        MONITORINFO monitor{sizeof(MONITORINFO)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor);
        RECT outer{}, client{};
        GetWindowRect(window, &outer); GetClientRect(window, &client);
        int frameWidth = (outer.right - outer.left) - client.right;
        int frameHeight = (outer.bottom - outer.top) - client.bottom;
        int availableWidth = monitor.rcWork.right - monitor.rcWork.left - frameWidth;
        int availableHeight = monitor.rcWork.bottom - monitor.rcWork.top - frameHeight;
        auto size = StartupSize(availableWidth, availableHeight);
        SetWindowMinSize(std::min(800, size.width), std::min(480, size.height));
        SetWindowSize(size.width, size.height);
        SetWindowPosition(monitor.rcWork.left + (availableWidth - size.width) / 2,
                          monitor.rcWork.top + (availableHeight - size.height) / 2);
#ifndef WIN2STAT_TEST
        ClearWindowState(FLAG_WINDOW_HIDDEN);
#endif
        SetExitKey(KEY_NULL);
        LoadFonts();
        std::error_code ec;
        rootPath_ = initialPath.empty() ? fs::current_path().root_path() : fs::absolute(initialPath, ec);
        if (ec || !fs::is_directory(rootPath_, ec)) rootPath_ = fs::current_path().root_path();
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
        while (!exitRequested_) {
            if (WindowShouldClose() && modal_ != ModalType::Unsaved) {
                if (!GuardUnsaved([this] { exitRequested_ = true; })) break;
            }
            Update();
            BeginDrawing();
            Draw();
            EndDrawing();
        }
    }

private:
    bool GuardUnsaved(std::function<void()> action) {
        if (!editorDirty_) return false;
        pendingAction_ = std::move(action);
        modal_ = ModalType::Unsaved;
        modalOpenedThisFrame_ = true;
        editorFocused_ = search_.active = false;
        gUiEnabled = false;
        return true;
    }

    void FinishUnsaved(bool save) {
        if (save && !SaveEditor()) return;
        editorDirty_ = false;
        if (!save) {
            fs::path path = editorPath_;
            CloseEditor();
            if (!path.empty()) LoadEditor(path);
        }
        modal_ = ModalType::None;
        auto action = std::move(pendingAction_);
        pendingAction_ = {};
        if (action) action();
    }

    void CloseEditor() {
        editorOpen_ = editorDirty_ = editorFocused_ = false;
        editorText_.clear(); editorPath_.clear();
        editorScroll_ = {}; editorHorizontal_ = {};
    }

    void InvalidateTree() {
        tilesDirty_ = true; cachedCurrent_ = nullptr; tiles_.clear(); lastClickedNode_ = nullptr;
    }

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
        if (GuardUnsaved([this, path = fs::path(p)] { StartScan(path); })) return;
        fs::path scanPath = p; // p can refer to a node that is about to be destroyed.
        CloseEditor(); InvalidateTree(); expanded_.clear(); listScroll_ = {}; sidebarScroll_ = {};
        pendingVolume_.reset();
        allVolumes_ = false;
        rootPath_ = scanPath;
        current_ = nullptr; selected_ = nullptr; tree_.reset(); tiles_.clear();
        scanner_.Start(scanPath);
        scanStart_ = std::chrono::steady_clock::now();
        SetWindowTitle("Win2Stat - Scanning");
        toast_ = {"Scanning " + PathText(scanPath), theme::cyan, 2.5f};
    }

    void StartScanAll() {
        if (deleteInProgress_) return;
        if (GuardUnsaved([this] { StartScanAll(); })) return;
        CloseEditor(); InvalidateTree(); expanded_.clear(); listScroll_ = {}; sidebarScroll_ = {};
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
        if (IsWindowResized()) tilesDirty_ = true;
        PollDelete();
        if (auto result = scanner_.TakeResult()) {
            lastScanSeconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - scanStart_).count();
            tree_ = std::move(result);
            current_ = tree_.get();
            selected_ = current_;
            expanded_[current_] = true;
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
        if (modal_ != ModalType::None || deleteInProgress_) return;
        if (ControlDown() && IsKeyPressed(KEY_S) && editorOpen_) SaveEditor();
        if (ControlDown() && IsKeyPressed(KEY_R)) { Rescan(); return; }
        if (ControlDown() && IsKeyPressed(KEY_F)) { search_.active = true; editorFocused_ = false; }
        if (ControlDown() && IsKeyPressed(KEY_N)) { OpenModal(ShiftDown() ? ModalType::NewFolder : ModalType::NewFile); return; }
        if (search_.active) return;
        if (editorOpen_ && editorFocused_) { HandleEditorInput(); return; }
        if (IsKeyPressed(KEY_BACKSPACE)) NavigateUp();
        if (IsKeyPressed(KEY_F2) && CanDeleteSelected()) OpenModal(ModalType::Rename);
        if (IsKeyPressed(KEY_DELETE) && CanDeleteSelected()) OpenModal(ModalType::DeleteConfirm);
    }

    void Navigate(Node* node) {
        if (deleteInProgress_) return;
        if (!node) return;
        if (!node->directory) { Select(node); return; }
        if (GuardUnsaved([this, node] { Navigate(node); })) return;
        CloseEditor();
        current_ = node; selected_ = node; search_.value.clear(); tilesDirty_ = true; listScroll_ = {}; inspectorScroll_ = {};
        for (Node* ancestor = node; ancestor; ancestor = ancestor->parent) expanded_[ancestor] = true;
    }

    void NavigateUp() {
        if (!current_ || current_ == tree_.get()) return;
        if (current_->parent) Navigate(current_->parent);
    }

    Node* FindByPath(Node* n, const fs::path& p) {
        if (!n) return nullptr;
        if (NodePath(n) == p) return n;
        for (auto& c : n->children) if (c->directory || NodePath(c.get()) == p) {
            if (auto found = FindByPath(c.get(), p)) return found;
        }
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
        bool includedInScan = allVolumes_ || rootPath_ == drive.root_path();
        if (!includedInScan) { StartScan(drive); return; }
        if (tree_) {
            Node* volume = allVolumes_ ? FindByPath(tree_.get(), drive.root_path()) : tree_.get();
            if (volume) Navigate(volume); else StartScan(drive);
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
        if (node == selected_) return;
        if (GuardUnsaved([this, node] { Select(node); })) return;
        CloseEditor(); inspectorScroll_ = {};
        selected_ = node;
        if (node && !node->directory && IsEditable(NodePath(node)) && node->size <= 2 * 1024 * 1024) LoadEditor(NodePath(node));
    }

    bool IsEditable(const fs::path& p) {
        static const std::vector<std::string> exts = {".txt", ".md", ".json", ".xml", ".yaml", ".yml", ".ini", ".cfg", ".log", ".csv", ".cpp", ".c", ".h", ".hpp", ".cs", ".js", ".ts", ".py", ".rs", ".html", ".css", ".sql", ".ps1"};
        auto ext = Lower(Narrow(p.extension().wstring()));
        return ext.empty() || std::find(exts.begin(), exts.end(), ext) != exts.end();
    }

    void LoadEditor(const fs::path& p) {
        std::ifstream f(p, std::ios::binary);
        if (!f) { toast_ = {"Could not open file for editing", theme::danger, 4}; return; }
        editorText_.assign(std::istreambuf_iterator<char>(f), {});
        if (editorText_.size() > 2 * 1024 * 1024 || editorText_.find('\0') != std::string::npos) {
            CloseEditor(); toast_ = {"Use Open for binary files or files over 2 MB", theme::amber, 4}; return;
        }
        editorPath_ = p;
        editorNewline_ = editorText_.find("\r\n") != std::string::npos ? "\r\n" : "\n";
        editorCaret_ = 0;
        editorOpen_ = true; editorDirty_ = false; editorScroll_ = {}; editorHorizontal_ = {}; editorFollowCaret_ = true; editorLayoutDirty_ = true;
    }

    bool SaveEditor() {
        if (!editorOpen_ || editorPath_.empty()) return false;
        std::string error;
        if (!SaveFile(editorPath_, editorText_, error)) { toast_ = {"Couldn't save: " + error, theme::danger, 5}; return false; }
        if (auto node = FindByPath(tree_.get(), editorPath_)) {
            uint64_t previous = node->size, size = editorText_.size();
            for (Node* n = node; n; n = n->parent) n->size = n->size - previous + size;
        }
        InvalidateTree();
        editorDirty_ = false;
        toast_ = {"Saved " + NameOf(editorPath_), theme::lime, 3};
        return true;
    }

    void HandleEditorInput() {
        if (!editorFocused_) return;
        size_t previousCaret = editorCaret_;
        int c;
        while ((c = GetCharPressed()) > 0) {
            if (c >= 32 && !ControlDown()) {
                int length = 0; const char* utf8 = CodepointToUTF8(c, &length);
                InsertEditor(std::string(utf8, length));
            }
        }
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && editorCaret_ > 0) {
            size_t start = PreviousCharacter(editorText_, editorCaret_);
            if (editorText_[start] == '\n' && start > 0 && editorText_[start - 1] == '\r') --start;
            editorText_.erase(start, editorCaret_ - start); editorCaret_ = start; editorDirty_ = editorLayoutDirty_ = true;
        }
        if ((IsKeyPressed(KEY_DELETE) || IsKeyPressedRepeat(KEY_DELETE)) && editorCaret_ < editorText_.size()) {
            size_t end = NextCharacter(editorText_, editorCaret_);
            if (editorText_[editorCaret_] == '\r' && end < editorText_.size() && editorText_[end] == '\n') ++end;
            editorText_.erase(editorCaret_, end - editorCaret_); editorDirty_ = editorLayoutDirty_ = true;
        }
        if ((IsKeyPressed(KEY_LEFT) || IsKeyPressedRepeat(KEY_LEFT)) && editorCaret_ > 0) {
            editorCaret_ = PreviousCharacter(editorText_, editorCaret_);
            if (editorText_[editorCaret_] == '\n' && editorCaret_ > 0 && editorText_[editorCaret_ - 1] == '\r') --editorCaret_;
        }
        if ((IsKeyPressed(KEY_RIGHT) || IsKeyPressedRepeat(KEY_RIGHT)) && editorCaret_ < editorText_.size()) {
            editorCaret_ = NextCharacter(editorText_, editorCaret_);
            if (editorCaret_ < editorText_.size() && editorText_[editorCaret_ - 1] == '\r' && editorText_[editorCaret_] == '\n') ++editorCaret_;
        }
        if (IsKeyPressed(KEY_HOME)) {
            if (editorCaret_ == 0) editorCaret_ = 0;
            else { auto start = editorText_.rfind('\n', editorCaret_ - 1); editorCaret_ = start == std::string::npos ? 0 : start + 1; }
        }
        if (IsKeyPressed(KEY_END)) { auto end = editorText_.find('\n', editorCaret_); editorCaret_ = end == std::string::npos ? editorText_.size() : end; if (editorCaret_ > 0 && editorText_[editorCaret_ - 1] == '\r') --editorCaret_; }
        if (IsKeyPressed(KEY_UP)) MoveEditorCaret(-1);
        if (IsKeyPressed(KEY_DOWN)) MoveEditorCaret(1);
        if (IsKeyPressed(KEY_ENTER)) InsertEditor(editorNewline_);
        if (IsKeyPressed(KEY_TAB)) InsertEditor("    ");
        if (ControlDown() && IsKeyPressed(KEY_V)) {
            const char* ctext = GetClipboardText();
            if (ctext) InsertEditor(ctext);
        }
        if (IsKeyPressed(KEY_ESCAPE)) editorFocused_ = false;
        if (editorCaret_ != previousCaret) editorFollowCaret_ = true;
    }

    void InsertEditor(const std::string& text) {
        if (editorText_.size() + text.size() > 2 * 1024 * 1024) { toast_ = {"Editor limit: 2 MB", theme::amber, 3}; return; }
        editorText_.insert(editorCaret_, text); editorCaret_ += text.size(); editorDirty_ = editorLayoutDirty_ = true; editorFollowCaret_ = true;
    }

    void MoveEditorCaret(int direction) {
        size_t lineStart = editorCaret_ ? editorText_.rfind('\n', editorCaret_ - 1) : std::string::npos;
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
        while (editorCaret_ > 0 && editorCaret_ < editorText_.size() && (static_cast<unsigned char>(editorText_[editorCaret_]) & 0xc0) == 0x80) --editorCaret_;
        if (editorCaret_ > 0 && editorText_[editorCaret_ - 1] == '\r') --editorCaret_;
    }

    void OpenExternal(const fs::path& p) { ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

    void OpenModal(ModalType type) {
        if (deleteInProgress_) { toast_ = {"Delete in progress", theme::amber, 2}; return; }
        if ((type == ModalType::NewFile || type == ModalType::NewFolder) && (!current_ || current_->path.empty())) {
            toast_ = {"Open a drive first", theme::amber, 3}; return;
        }
        if ((type == ModalType::DeleteConfirm || type == ModalType::Rename) && !CanDeleteSelected()) return;
        if (GuardUnsaved([this, type] { OpenModal(type); })) return;
        modal_ = type; modalInput_.value.clear(); modalInput_.active = true;
        search_.active = editorFocused_ = false;
        modalOpenedThisFrame_ = true; gUiEnabled = false;
        if (type == ModalType::Rename && selected_) modalInput_.value = selected_->name;
    }

    void PerformModal() {
        if (!current_ || deleteInProgress_) return;
        if (modal_ == ModalType::DeleteConfirm) { if (CanDeleteSelected()) BeginDelete(); return; }
        if (!ValidItemName(modalInput_.value)) { toast_ = {"Enter a valid name without a path or reserved characters", theme::danger, 4}; return; }
        std::error_code ec;
        fs::path target;
        switch (modal_) {
            case ModalType::NewFile:
                if (current_->path.empty()) return;
                target = current_->path / Widen(modalInput_.value);
                { std::string error; if (!CreateEmptyFile(target, error)) { toast_ = {"Could not create: " + error, theme::danger, 4}; return; } }
                AddCreated(target, false);
                toast_ = {"File created", theme::lime, 3}; break;
            case ModalType::NewFolder:
                if (current_->path.empty()) return;
                target = current_->path / Widen(modalInput_.value);
                if (!fs::create_directory(target, ec)) { toast_ = {"Could not create folder: " + (ec ? ec.message() : "name already exists"), theme::danger, 4}; return; }
                AddCreated(target, true);
                toast_ = {"Folder created", theme::lime, 3}; break;
            case ModalType::Rename:
                if (!CanDeleteSelected()) return;
                target = NodePath(selected_).parent_path() / Widen(modalInput_.value);
                fs::rename(NodePath(selected_), target, ec);
                if (ec) { toast_ = {"Couldn't rename: " + ec.message(), theme::danger, 4}; return; }
                selected_->name = modalInput_.value;
                RebasePaths(selected_, target);
                selected_->kind = KindFor(target, selected_->directory);
                CloseEditor();
                if (!selected_->directory && IsEditable(target) && selected_->size <= 2 * 1024 * 1024) LoadEditor(target);
                InvalidateTree();
                toast_ = {"Renamed", theme::lime, 3}; break;
            default: return;
        }
        modal_ = ModalType::None;
        modalInput_.active = false;
    }

    static void RebasePaths(Node* node, const fs::path& path) {
        if (!node->directory) return; // File paths are derived from their parent.
        node->path = path;
        for (auto& child : node->children) RebasePaths(child.get(), path / Widen(child->name));
    }

    void AddCreated(const fs::path& path, bool directory) {
        auto node = std::make_unique<Node>();
        node->parent = current_; node->name = NameOf(path); node->directory = directory;
        node->kind = KindFor(path, directory); node->fileCount = directory ? 0 : 1;
        if (directory) node->path = path;
        Node* created = node.get();
        current_->children.insert(current_->children.begin(), std::move(node));
        for (Node* n = current_; n; n = n->parent) { if (directory) ++n->folderCount; else ++n->fileCount; }
        search_.value.clear(); listScroll_ = {}; view_ = ViewMode::List;
        InvalidateTree(); Select(created);
        editorFocused_ = editorOpen_;
    }

    bool CanDeleteSelected() const {
        if (deleteInProgress_ || !selected_ || selected_ == tree_.get()) return false;
        fs::path path = NodePath(selected_);
        return !path.empty() && path != path.root_path();
    }

    void BeginDelete() {
        if (!CanDeleteSelected()) return;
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
        for (Node* n = current_; n; n = n->parent) if (n == victim) { current_ = parent; listScroll_ = {}; break; }
        for (Node* n = selected_; n; n = n->parent) if (n == victim) { selected_ = parent; CloseEditor(); break; }
        for (Node* n = parent; n; n = n->parent) {
            n->size = n->size > removedSize ? n->size - removedSize : 0;
            n->fileCount = n->fileCount > removedFiles ? n->fileCount - removedFiles : 0;
            n->folderCount = n->folderCount > removedFolders ? n->folderCount - removedFolders : 0;
        }
        ForgetExpansion(victim);
        std::erase_if(parent->children, [victim](const auto& child) { return child.get() == victim; });
        InvalidateTree();
    }

    void ForgetExpansion(Node* node) {
        expanded_.erase(node);
        for (auto& child : node->children) if (child->directory) ForgetExpansion(child.get());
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
        bool compact = w < 1180;
        bool drawer = compact && sidebarOpen_;
        gUiEnabled = modal_ == ModalType::None && !deleteInProgress_;
        DrawBackdrop(w, h);
        DrawTopbar({0, 0, static_cast<float>(w), 72});
        float left = compact ? 0.0f : 236.0f;
        float right = w < 1000 ? 290.0f : 326.0f;
        Rectangle sidebar{0, 72, 236, static_cast<float>(h - 106)};
        Rectangle inspector{w - right, 72, right, static_cast<float>(h - 106)};
        Rectangle content{left, 72, w - left - right, static_cast<float>(h - 106)};
        if (drawer) gUiEnabled = false;
        DrawContent(content);
        DrawInspector(inspector);
        gUiEnabled = modal_ == ModalType::None && !deleteInProgress_;
        if (!compact || drawer) DrawSidebar(sidebar);
        DrawStatus({0, static_cast<float>(h - 34), static_cast<float>(w), 34});
        if (modal_ != ModalType::None) {
            gUiEnabled = !modalOpenedThisFrame_;
            DrawModal(w, h);
        }
        if (toast_.life > 0) DrawToast(w, h);
        modalOpenedThisFrame_ = false;
        gUiEnabled = true;
    }

    void DrawTopbar(Rectangle r) {
        DrawRectangleRec(r, Color{7, 10, 20, 252});
        DrawLine(0, 71, GetScreenWidth(), 71, theme::edge);
        Label("WIN2", 18, 24, 22); Label("STAT", 72, 24, 22, theme::cyan);
        if (GetScreenWidth() < 1180 && Button({138, 17, 92, 39}, sidebarOpen_ ? "HIDE" : "FOLDERS", theme::cyan)) sidebarOpen_ = !sidebarOpen_;
        float searchX = GetScreenWidth() < 1180 ? 242.0f : 166.0f;
        Rectangle searchR{searchX, 17, GetScreenWidth() - searchX - 232, 39};
        auto previous = search_.value;
        search_.Draw(searchR, "Search files");
        if (search_.active) editorFocused_ = false;
        if (previous != search_.value) listScroll_ = {};
        float x = GetScreenWidth() - 218.0f;
        if (Button({x, 17, 58, 39}, "MAP", theme::violet, view_ == ViewMode::Map)) view_ = ViewMode::Map;
        if (Button({x + 64, 17, 58, 39}, "LIST", theme::violet, view_ == ViewMode::List)) view_ = ViewMode::List;
        if (Button({x + 132, 17, 68, 39}, "SCAN", theme::magenta)) Rescan();
    }

    void CollectTreeRows(Node* node, int depth, std::vector<std::pair<Node*, int>>& rows) {
        if (!node) return;
        rows.emplace_back(node, depth);
        if (expanded_[node]) for (auto& child : node->children) if (child->directory) CollectTreeRows(child.get(), depth + 1, rows);
    }

    void DrawSidebar(Rectangle r) {
        DrawRectangleRec(r, theme::panel);
        DrawLine(static_cast<int>(r.width - 1), static_cast<int>(r.y), static_cast<int>(r.width - 1), static_cast<int>(r.y + r.height), theme::edge);
        std::vector<std::pair<Node*, int>> rows;
        CollectTreeRows(tree_.get(), 0, rows);
        float contentHeight = 154 + static_cast<float>(drives_.size()) * 58 + static_cast<float>(rows.size()) * 28;
        ScrollPane(r, contentHeight, sidebarScroll_);
        BeginClip({r.x, r.y, r.width - 14, r.height});
        float y = r.y + 20 - sidebarScroll_.offset;
        Label("VOLUMES", 18, y, 12, theme::muted); y += 26;
        Rectangle allRow{8, y, r.width - 24, 40};
        bool active = allVolumes_ && (!current_ || current_ == tree_.get());
        if (active || UiHit(allRow)) DrawRectangleRec(allRow, WithAlpha(theme::magenta, 20));
        Label("THIS PC", 24, y + 11, 14, active ? theme::magenta : theme::muted);
        if (UiHit(allRow) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) { ShowThisPc(); sidebarOpen_ = false; EndClip(); return; }
        y += 46;
        for (auto& drive : drives_) {
            active = current_ && NodePath(current_).root_path() == drive.root_path();
            Rectangle row{8, y, r.width - 24, 52};
            if (active || UiHit(row)) DrawRectangleRec(row, WithAlpha(theme::cyan, 18));
            Label(PathText(drive), 24, y + 10, 16, active ? theme::text : theme::muted);
            ULARGE_INTEGER freeBytes{}, totalBytes{};
            if (GetDiskFreeSpaceExW(drive.c_str(), &freeBytes, &totalBytes, nullptr) && totalBytes.QuadPart) {
                float used = 1 - static_cast<float>(static_cast<double>(freeBytes.QuadPart) / static_cast<double>(totalBytes.QuadPart));
                DrawRectangle(24, static_cast<int>(y + 34), 176, 3, theme::edge);
                DrawRectangle(24, static_cast<int>(y + 34), static_cast<int>(176 * used), 3, theme::cyan);
            }
            if (UiHit(row) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) { ShowDrive(drive); sidebarOpen_ = false; EndClip(); return; }
            y += 58;
        }
        y += 12; Label("FOLDERS", 18, y, 12, theme::muted); y += 30;
        for (auto [node, depth] : rows) {
            float indent = std::min(depth * 12.0f, 96.0f);
            Rectangle row{8 + indent, y, r.width - 24 - indent, 27};
            if (y + 28 >= r.y && y <= r.y + r.height) {
                if (node == current_ || UiHit(row)) DrawRectangleRec(row, WithAlpha(theme::cyan, 20));
                bool hasFolders = std::any_of(node->children.begin(), node->children.end(), [](const auto& c) { return c->directory; });
                Label(hasFolders ? (expanded_[node] ? "v" : ">") : "-", row.x + 4, y + 6, 12, theme::cyan);
                Label(Elide(node->name, row.width - 28, 14), row.x + 23, y + 5, 14, node == current_ ? theme::text : theme::muted);
                if (UiHit(row) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    if (GetMouseX() < row.x + 22 && hasFolders) expanded_[node] = !expanded_[node];
                    else { Navigate(node); sidebarOpen_ = false; }
                    break;
                }
            }
            y += 28;
        }
        EndClip();
    }

    void DrawContent(Rectangle r) {
        DrawRectangleRec(r, Color{7, 10, 19, 242});
        DrawBreadcrumbs({r.x, r.y, r.width, 108});
        Rectangle body{r.x + 14, r.y + 120, r.width - 28, std::max(1.0f, r.height - 134)};
        if (scanner_.Progress().running) DrawScanning(body);
        else if (!current_) DrawEmpty(body);
        else if (view_ == ViewMode::Map) DrawMap(body);
        else DrawList(body);
    }

    void DrawBreadcrumbs(Rectangle r) {
        DrawLine(static_cast<int>(r.x), static_cast<int>(r.y + r.height), static_cast<int>(r.x + r.width), static_cast<int>(r.y + r.height), theme::edge);
        bool canGoUp = current_ && current_->parent;
        if (Button({r.x + 14, r.y + 12, 34, 34}, "<", theme::cyan, false, canGoUp)) NavigateUp();
        std::string path = current_ ? (current_->path.empty() ? current_->name : PathText(current_->path)) : (allVolumes_ ? "THIS PC" : PathText(rootPath_));
        Label(Elide(path, r.width - 78, 14), r.x + 60, r.y + 12, 14);
        if (current_) Label(Elide(FormatBytes(current_->size) + "   " + std::to_string(current_->fileCount) + " files", r.width - 78, 12), r.x + 60, r.y + 33, 12, theme::muted);
        bool canCreate = current_ && !current_->path.empty() && !scanner_.Progress().running;
        if (Button({r.x + 14, r.y + 61, 110, 34}, "NEW FILE", theme::cyan, true, canCreate)) OpenModal(ModalType::NewFile);
        if (Button({r.x + 132, r.y + 61, 132, 34}, "NEW FOLDER", theme::cyan, false, canCreate)) OpenModal(ModalType::NewFolder);
    }

    void DrawScanning(Rectangle r) {
        auto& p = scanner_.Progress();
        float cx = r.x + r.width / 2, cy = r.y + std::max(0.0f, (r.height - 224) / 2) + 50;
        float time = static_cast<float>(GetTime());
        for (int i = 0; i < 4; ++i) DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), 22 + i * 8 + std::sin(time * 2 + i) * 3, WithAlpha(i % 2 ? theme::magenta : theme::cyan, static_cast<unsigned char>(100 - i * 18)));
        DrawCircleSector({cx, cy}, 26, time * 140, time * 140 + 74, 24, WithAlpha(theme::cyan, 100));
        Label("SCANNING", cx - 51, cy + 57, 18, theme::text);
        auto stats = std::to_string(p.files.load()) + " files   " + FormatBytes(p.bytes.load());
        auto sw = MeasureTextEx(UiFont(), stats.c_str(), 14, UiSpacing(14)).x;
        Label(stats, cx - sw / 2, cy + 81, 14, theme::cyan);
        std::string path;
        { std::scoped_lock lock(p.pathMutex); path = p.currentPath; }
        path = Elide(path, r.width * .72f, 13);
        auto pw = MeasureTextEx(UiFont(), path.c_str(), 13, UiSpacing(13)).x;
        Label(path, cx - pw / 2, cy + 103, 13, theme::muted);
        float sweep = std::fmod(time * 160, r.width);
        DrawRectangleGradientH(static_cast<int>(r.x), static_cast<int>(r.y + r.height - 6), static_cast<int>(r.width), 2, theme::magenta, theme::cyan);
        DrawRectangle(static_cast<int>(r.x + sweep - 24), static_cast<int>(r.y + r.height - 9), 48, 8, WithAlpha(theme::cyan, 70));
        if (Button({cx - 48, std::min(cy + 133, r.y + r.height - 40), 96, 35}, "CANCEL", theme::danger)) p.cancel = true;
    }

    void DrawEmpty(Rectangle r) {
        Label("No files", r.x + r.width / 2 - 34, r.y + r.height / 2, 16, theme::muted);
    }

    void DrawMap(Rectangle r) {
        auto visible = VisibleChildren();
        if (visible.empty()) { Label(search_.value.empty() ? "No files" : "No results", r.x + 24, r.y + 26, 16, theme::muted); return; }
        if (tilesDirty_ || cachedSearch_ != search_.value || cachedCurrent_ != current_ ||
            cachedMapRect_.x != r.x || cachedMapRect_.y != r.y || cachedMapRect_.width != r.width || cachedMapRect_.height != r.height) {
            tiles_.clear();
            BuildTiles(visible, r, 0, tiles_);
            tilesDirty_ = false; cachedSearch_ = search_.value; cachedCurrent_ = current_;
            cachedMapRect_ = r;
        }
        Vector2 mouse = GetMousePosition();
        Node* hovered = nullptr;
        int bestDepth = -1;
        for (auto& t : tiles_) if (UiHit(t.rect) && t.depth >= bestDepth) { hovered = t.node; bestDepth = t.depth; }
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
        if (hovered && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) ClickNode(hovered);
        if (hovered) DrawHoverCard(hovered, mouse);
    }

    void DrawHoverCard(Node* n, Vector2 mouse) {
        Rectangle card{mouse.x + 15, mouse.y + 15, 210, 58};
        card.x = std::clamp(card.x, 4.0f, GetScreenWidth() - card.width - 4);
        card.y = std::clamp(card.y, 76.0f, GetScreenHeight() - card.height - 38);
        FillRound(card, .12f, Color{6, 10, 20, 245}); StrokeRound(card, .12f, KindColor(n->kind));
        Label(Elide(n->name, 186, 14), card.x + 12, card.y + 10, 14, theme::text);
        Label(FormatBytes(n->size) + "   " + KindName(n->kind), card.x + 12, card.y + 33, 12, KindColor(n->kind));
    }

    void ClickNode(Node* node) {
        bool doubleClick = node == lastClickedNode_ && GetTime() - lastClick_ < .34;
        Select(node);
        if (doubleClick && modal_ == ModalType::None) {
            if (node->directory) Navigate(node);
            else OpenExternal(NodePath(node));
        }
        lastClickedNode_ = node; lastClick_ = GetTime();
    }

    void DrawList(Rectangle r) {
        auto items = VisibleChildren();
        bool showType = r.width >= 490;
        Label("NAME", r.x + 14, r.y + 8, 12, theme::muted);
        if (showType) Label("TYPE", r.x + r.width - 210, r.y + 8, 12, theme::muted);
        Label("SIZE", r.x + r.width - 92, r.y + 8, 12, theme::muted);
        DrawLine(static_cast<int>(r.x), static_cast<int>(r.y + 29), static_cast<int>(r.x + r.width), static_cast<int>(r.y + 29), theme::edge);
        Rectangle body{r.x, r.y + 34, r.width, std::max(1.0f, r.height - 34)};
        ScrollPane(body, static_cast<float>(items.size()) * 43, listScroll_, 43 * 3);
        BeginClip({body.x, body.y, body.width - 14, body.height});
        size_t first = static_cast<size_t>(listScroll_.offset / 43);
        float y = body.y + static_cast<float>(first) * 43 - listScroll_.offset;
        for (size_t i = first; i < items.size() && y < body.y + body.height; ++i, y += 43) {
            Node* n = items[i]; Rectangle row{r.x, y, r.width - 14, 42}; bool hover = UiHit(row); bool sel = n == selected_;
            if (sel || hover) DrawRectangleRec(row, WithAlpha(theme::cyan, sel ? 20 : 10));
            DrawCircle(static_cast<int>(r.x + 16), static_cast<int>(y + 20), 4, KindColor(n->kind));
            Label(Elide(n->name, r.width - (showType ? 254 : 140), 15), r.x + 30, y + 11, 15);
            if (showType) Label(KindName(n->kind), r.x + r.width - 210, y + 12, 12, KindColor(n->kind));
            auto sz = FormatBytes(n->size); auto sw = MeasureTextEx(UiFont(), sz.c_str(), 13, UiSpacing(13)).x;
            Label(sz, r.x + r.width - sw - 22, y + 11, 13, theme::muted);
            DrawLine(static_cast<int>(r.x), static_cast<int>(y + 41), static_cast<int>(r.x + r.width - 14), static_cast<int>(y + 41), WithAlpha(theme::edge, 120));
            if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) { ClickNode(n); break; }
        }
        if (items.empty()) Label(search_.value.empty() ? "This folder is empty" : "No results", r.x + 14, body.y + 20, 14, theme::muted);
        EndClip();
    }

    void DrawInspector(Rectangle r) {
        DrawRectangleRec(r, theme::panel);
        DrawLine(static_cast<int>(r.x), static_cast<int>(r.y), static_cast<int>(r.x), static_cast<int>(r.y + r.height), theme::edge);
        float x = r.x + 16, y = r.y + 16, width = r.width - 32;
        if (!selected_) { Label("Select a file or folder", x, y, 14, theme::muted); return; }
        Label(Elide(selected_->name, width, 17), x, y, 17); y += 26;
        Label(std::string(KindName(selected_->kind)) + "   " + FormatBytes(selected_->size), x, y, 13, KindColor(selected_->kind)); y += 25;
        Label("PATH", x, y, 12, theme::muted); y += 18;
        Label(Elide(PathText(NodePath(selected_)), width, 12), x, y, 12, theme::muted); y += 28;
        float bw = (width - 8) / 2;
        if (Button({x, y, bw, 34}, "OPEN", theme::cyan)) { selected_->directory ? Navigate(selected_) : OpenExternal(NodePath(selected_)); return; }
        bool canEdit = !selected_->directory && IsEditable(NodePath(selected_)) && selected_->size <= 2 * 1024 * 1024;
        if (Button({x + bw + 8, y, bw, 34}, "EDIT", theme::lime, editorFocused_, canEdit)) {
            if (!editorOpen_) LoadEditor(NodePath(selected_));
            editorFocused_ = editorOpen_; search_.active = false;
            editorFocusRequested_ = true;
        }
        y += 42;
        if (Button({x, y, bw, 34}, "RENAME", theme::violet, false, CanDeleteSelected())) OpenModal(ModalType::Rename);
        if (Button({x + bw + 8, y, bw, 34}, "DELETE", theme::danger, false, CanDeleteSelected())) OpenModal(ModalType::DeleteConfirm);
        y += 48;
        if (selected_->directory) {
            Rectangle body{x, y, width, std::max(1.0f, r.y + r.height - y - 12)};
            std::unordered_map<Kind, uint64_t> sums;
            for (auto& c : selected_->children) sums[c->kind] += c->size;
            ScrollPane(body, 62 + static_cast<float>(sums.size()) * 38, inspectorScroll_);
            BeginClip({body.x, body.y, body.width - 14, body.height});
            y -= inspectorScroll_.offset;
            Label(std::to_string(selected_->fileCount) + " files / " + std::to_string(selected_->folderCount) + " folders", x, y, 13, theme::muted); y += 30;
            Label("BY TYPE", x, y, 12, theme::muted); y += 26;
            for (auto kind : {Kind::Folder, Kind::Video, Kind::Image, Kind::Audio, Kind::Code, Kind::Archive, Kind::Document, Kind::Executable, Kind::Other}) {
                auto found = sums.find(kind); if (found == sums.end()) continue;
                uint64_t amount = found->second;
                float ratio = selected_->size ? static_cast<float>(static_cast<double>(amount) / selected_->size) : 0;
                Label(KindName(kind), x, y, 12, KindColor(kind));
                auto size = FormatBytes(amount); float sw = MeasureTextEx(UiFont(), size.c_str(), 12, UiSpacing(12)).x;
                Label(size, x + width - sw - 18, y, 12, theme::muted);
                DrawRectangle(static_cast<int>(x), static_cast<int>(y + 19), static_cast<int>(width - 18), 4, theme::edge);
                DrawRectangle(static_cast<int>(x), static_cast<int>(y + 19), static_cast<int>((width - 18) * ratio), 4, KindColor(kind)); y += 38;
            }
            EndClip();
        } else if (editorOpen_) {
            Label(editorDirty_ ? "TEXT EDITOR / UNSAVED" : "TEXT EDITOR", x, y, 12, editorDirty_ ? theme::amber : theme::muted); y += 22;
            Rectangle edit{x, y, width, std::max(32.0f, r.y + r.height - y - 52)};
            DrawEditor(edit);
            if (Button({x, r.y + r.height - 42, width, 32}, editorDirty_ ? "SAVE CHANGES  (Ctrl+S)" : "SAVED", theme::lime, editorDirty_, editorDirty_)) SaveEditor();
        } else {
            Label("Open in its default application", x, y, 13, theme::muted);
            Label("Text editor supports files up to 2 MB", x, y + 24, 12, theme::muted);
        }
    }

    void DrawEditor(Rectangle r) {
        FillRound(r, .04f, Color{5, 8, 16, 255}); StrokeRound(r, .04f, editorFocused_ ? theme::cyan : theme::edge);
        constexpr float lineH = 18, fontSize = 13;
        if (editorLayoutDirty_) {
          editorLines_ = {0}; editorLongest_ = 0;
          for (size_t start = 0; start <= editorText_.size();) {
            size_t end = editorText_.find('\n', start);
            if (end == std::string::npos) end = editorText_.size();
            std::string line = editorText_.substr(start, end - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            editorLongest_ = std::max(editorLongest_, MeasureTextEx(MonoFont(), line.c_str(), fontSize, 0).x);
            if (end == editorText_.size()) break;
            start = end + 1; editorLines_.push_back(start);
          }
          editorLayoutDirty_ = false;
        }
        const auto& starts = editorLines_;
        float gutter = std::max(34.0f, MeasureTextEx(MonoFont(), std::to_string(starts.size()).c_str(), fontSize, 0).x + 12);
        Rectangle viewport{r.x + gutter, r.y + 5, std::max(1.0f, r.width - gutter - 14), std::max(1.0f, r.height - 20)};
        size_t caretLine = static_cast<size_t>(std::upper_bound(starts.begin(), starts.end(), editorCaret_) - starts.begin() - 1);
        float caretWidth = MeasureTextEx(MonoFont(), editorText_.substr(starts[caretLine], editorCaret_ - starts[caretLine]).c_str(), fontSize, 0).x;
        if (editorFollowCaret_) {
            float caretY = static_cast<float>(caretLine) * lineH;
            if (caretY < editorScroll_.offset) editorScroll_.offset = caretY;
            if (caretY + lineH > editorScroll_.offset + viewport.height) editorScroll_.offset = caretY + lineH - viewport.height;
            if (caretWidth < editorHorizontal_.offset) editorHorizontal_.offset = caretWidth;
            if (caretWidth + 8 > editorHorizontal_.offset + viewport.width) editorHorizontal_.offset = caretWidth + 8 - viewport.width;
            editorFollowCaret_ = false;
        }
        if (UiHit(r)) {
            Vector2 wheel = GetMouseWheelMoveV();
            if (ShiftDown()) editorHorizontal_.offset -= wheel.y * 48;
            editorHorizontal_.offset -= wheel.x * 48;
        }
        ScrollPane({r.x, viewport.y, r.width, viewport.height}, static_cast<float>(starts.size()) * lineH, editorScroll_, lineH * 3);
        ScrollPane({viewport.x, r.y, viewport.width, r.height}, editorLongest_ + 10, editorHorizontal_, 0, true);
        if (gUiEnabled && IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && !editorFocusRequested_) {
            if (UiHit(viewport)) {
                editorFocused_ = true; search_.active = false;
                size_t line = std::min(starts.size() - 1, static_cast<size_t>(std::max(0.0f, (GetMouseY() - viewport.y + editorScroll_.offset) / lineH)));
                size_t start = starts[line], end = editorText_.find('\n', start);
                if (end == std::string::npos) end = editorText_.size();
                if (end > start && editorText_[end - 1] == '\r') --end;
                float clickedX = GetMouseX() - viewport.x + editorHorizontal_.offset;
                editorCaret_ = start;
                for (size_t at = start; at < end; at = NextCharacter(editorText_, at)) {
                    size_t next = NextCharacter(editorText_, at);
                    float before = MeasureTextEx(MonoFont(), editorText_.substr(start, at - start).c_str(), fontSize, 0).x;
                    float after = MeasureTextEx(MonoFont(), editorText_.substr(start, next - start).c_str(), fontSize, 0).x;
                    if (clickedX < (before + after) / 2) break;
                    editorCaret_ = next;
                }
            } else if (!UiHit(r)) editorFocused_ = false;
        }
        editorFocusRequested_ = false;
        size_t first = static_cast<size_t>(editorScroll_.offset / lineH);
        BeginClip({r.x + 2, viewport.y, gutter - 4, viewport.height});
        for (size_t i = first; i < starts.size(); ++i) {
            float y = viewport.y + static_cast<float>(i) * lineH - editorScroll_.offset;
            if (y >= viewport.y + viewport.height) break;
            MonoLabel(std::to_string(i + 1), r.x + 5, y, fontSize, theme::muted);
        }
        EndClip();
        BeginClip(viewport);
        for (size_t i = first; i < starts.size(); ++i) {
            float y = viewport.y + static_cast<float>(i) * lineH - editorScroll_.offset;
            if (y >= viewport.y + viewport.height) break;
            size_t end = editorText_.find('\n', starts[i]); if (end == std::string::npos) end = editorText_.size();
            std::string line = editorText_.substr(starts[i], end - starts[i]);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            MonoLabel(line, viewport.x - editorHorizontal_.offset, y, fontSize);
        }
        if (editorText_.empty()) Label("Click here to type...", viewport.x, viewport.y, 13, theme::muted);
        if (editorFocused_ && std::fmod(GetTime(), 1.0) < .55) {
            float caretY = viewport.y + static_cast<float>(caretLine) * lineH - editorScroll_.offset;
            float caretX = viewport.x + caretWidth - editorHorizontal_.offset;
            DrawLineEx({caretX, caretY}, {caretX, caretY + lineH - 2}, 1.4f, theme::cyan);
        }
        EndClip();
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
        Rectangle box{w / 2.0f - 240, h / 2.0f - 128, 480, 256};
        FillRound(box, .08f, Color{7, 11, 22, 255});
        StrokeRound(box, .08f, modal_ == ModalType::DeleteConfirm ? theme::danger : theme::cyan, 1.5f);
        std::string title, desc, action = "CREATE";
        switch (modal_) {
            case ModalType::NewFile: title = "NEW FILE"; desc = "Include the file extension, for example notes.txt."; break;
            case ModalType::NewFolder: title = "NEW FOLDER"; desc = "Choose a folder name."; break;
            case ModalType::Rename: title = "RENAME"; desc = selected_ ? selected_->name : ""; action = "RENAME"; break;
            case ModalType::DeleteConfirm: title = "DELETE PERMANENTLY?"; desc = selected_ ? PathText(NodePath(selected_)) : ""; action = "DELETE"; break;
            case ModalType::Unsaved: title = "SAVE YOUR CHANGES?"; desc = NameOf(editorPath_); break;
            default: return;
        }
        Label(title, box.x + 24, box.y + 23, 18, modal_ == ModalType::DeleteConfirm ? theme::danger : theme::text);
        Label(Elide(desc, box.width - 48, 13), box.x + 24, box.y + 55, 13, theme::muted);
        if (modal_ == ModalType::Unsaved) {
            Label("Save before continuing, or discard your edits.", box.x + 24, box.y + 97, 14, theme::amber);
            if (Button({box.x + 24, box.y + 192, 132, 38}, "SAVE", theme::lime, true)) { FinishUnsaved(true); return; }
            if (Button({box.x + 170, box.y + 192, 132, 38}, "DISCARD", theme::danger)) { FinishUnsaved(false); return; }
        } else {
            bool submit = false;
            if (modal_ != ModalType::DeleteConfirm) {
                submit = modalInput_.Draw({box.x + 24, box.y + 88, box.width - 48, 42}, "Name", true);
                if (current_) Label(Elide("In: " + PathText(current_->path), box.width - 48, 12), box.x + 24, box.y + 147, 12, theme::muted);
            } else {
                Label("This cannot be undone.", box.x + 24, box.y + 96, 14, theme::danger);
                if (selected_ && selected_->directory) Label("The folder and all of its contents will be removed.", box.x + 24, box.y + 126, 13, theme::muted);
            }
            if (Button({box.x + 24, box.y + 192, 132, 38}, action, modal_ == ModalType::DeleteConfirm ? theme::danger : theme::cyan, true) || submit) { PerformModal(); return; }
        }
        if (Button({box.x + box.width - 156, box.y + 192, 132, 38}, "CANCEL", theme::muted) || (gUiEnabled && IsKeyPressed(KEY_ESCAPE))) {
            modal_ = ModalType::None; pendingAction_ = {}; modalInput_.active = false;
        }
    }

    void DrawToast(int w, int h) {
        auto shown = Elide(toast_.text, w - 88.0f, 14);
        auto tw = MeasureTextEx(UiFont(), shown.c_str(), 14, UiSpacing(14)).x;
        Rectangle r{w / 2.0f - tw / 2 - 20, h - 82.0f, tw + 40, 36};
        FillRound(r, .25f, Color{8, 14, 26, 245}); StrokeRound(r, .25f, toast_.color);
        DrawCircle(static_cast<int>(r.x + 14), static_cast<int>(r.y + 18), 3, toast_.color);
        Label(shown, r.x + 24, r.y + 10, 14, theme::text);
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
    Rectangle cachedMapRect_{};
    bool tilesDirty_ = true;
    std::string cachedSearch_;
    TextField search_, modalInput_;
    ViewMode view_ = ViewMode::Map;
    ModalType modal_ = ModalType::None;
    Toast toast_;
    ScrollState listScroll_, sidebarScroll_, inspectorScroll_;
    std::unordered_map<Node*, bool> expanded_;
    bool sidebarOpen_ = false;
    double lastClick_ = -1;
    Node* lastClickedNode_ = nullptr;
    bool editorOpen_ = false, editorDirty_ = false, editorFocused_ = false;
    bool allVolumes_ = false;
    bool deleteInProgress_ = false;
    bool modalOpenedThisFrame_ = false, exitRequested_ = false;
    std::function<void()> pendingAction_;
    Node* deletingNode_ = nullptr;
    std::future<DeleteResult> deleteFuture_;
    std::chrono::steady_clock::time_point scanStart_{};
    double lastScanSeconds_ = 0;
    std::string editorText_;
    fs::path editorPath_;
    std::string editorNewline_ = "\n";
    size_t editorCaret_ = 0;
    ScrollState editorScroll_, editorHorizontal_;
    bool editorFollowCaret_ = false, editorFocusRequested_ = false, editorLayoutDirty_ = true;
    std::vector<size_t> editorLines_{0};
    float editorLongest_ = 0;
};

#ifndef WIN2STAT_TEST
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
#endif

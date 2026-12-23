#define UNICODE
#define _UNICODE

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <objbase.h>
#include <initguid.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "WebView2.h"
#include "code_formatter.h"
#include "resource.h"

namespace {

constexpr wchar_t kClassName[] = L"MoYueWebViewMarkdown";
constexpr wchar_t kAppName[] = L"墨阅 Markdown";
constexpr UINT kSendDocumentMessage = WM_APP + 1;

// WebView2 runs several helper processes.  The editor only renders text, so
// GPU compositing and background services are switched off to save memory
// (measured: roughly 30% less private memory).  Set MOYUE_GPU=1 to opt back in
// to hardware acceleration on machines where software rendering is too slow.
constexpr wchar_t kLeanBrowserArguments[] =
    L"--renderer-process-limit=1 --disable-background-networking --disable-component-update "
    L"--disable-sync --disable-features=msSmartScreenProtection,OptimizationHints,Translate";

using CreateEnvironment = HRESULT(STDAPICALLTYPE*)(
    PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);

std::wstring ModuleDirectory() {
    std::vector<wchar_t> buffer(MAX_PATH);
    DWORD length = 0;
    while ((length = GetModuleFileNameW(nullptr, buffer.data(),
                                        static_cast<DWORD>(buffer.size()))) >= buffer.size() - 1)
        buffer.resize(buffer.size() * 2);
    std::wstring path(buffer.data(), length);
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring ParentDirectory(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring FileName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool StartsWith(const std::wstring& text, const wchar_t* prefix) { return text.rfind(prefix, 0) == 0; }

// ".md" or ".markdown", any case.
bool IsMarkdownPath(const std::wstring& path) {
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring extension = path.substr(dot);
    std::transform(extension.begin(), extension.end(), extension.begin(), towlower);
    return extension == L".md" || extension == L".markdown";
}

// Collapse ".." / "." segments and mixed slashes so tab/history deduplication matches real files.
std::wstring NormalizePath(const std::wstring& path) {
    if (path.empty()) return path;
    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!needed) return path;
    std::wstring full(needed, L'\0');
    const DWORD copied = GetFullPathNameW(path.c_str(), needed, full.data(), nullptr);
    if (!copied || copied >= needed) return path;
    full.resize(copied);
    while (full.size() > 3 && (full.back() == L'\\' || full.back() == L'/')) full.pop_back();
    return full;
}

// Owning COM pointer: Release() on scope exit.
struct ComRelease { void operator()(IUnknown* object) const { object->Release(); } };
template <typename T> using Com = std::unique_ptr<T, ComRelease>;

// Interface ids.  MinGW cannot evaluate __uuidof for the WebView2 headers, so each
// interface used here is mapped to its IID_<name> constant once, by name.
template <typename T> const IID& InterfaceId();
#define MOYUE_INTERFACE_ID(Type) template <> const IID& InterfaceId<Type>() { return IID_##Type; }
MOYUE_INTERFACE_ID(ICoreWebView2_3)
MOYUE_INTERFACE_ID(ICoreWebView2_7)
MOYUE_INTERFACE_ID(ICoreWebView2_11)
MOYUE_INTERFACE_ID(ICoreWebView2_16)
MOYUE_INTERFACE_ID(ICoreWebView2PrintToPdfCompletedHandler)
MOYUE_INTERFACE_ID(ICoreWebView2Settings3)
MOYUE_INTERFACE_ID(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler)
MOYUE_INTERFACE_ID(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler)
MOYUE_INTERFACE_ID(ICoreWebView2WebMessageReceivedEventHandler)
MOYUE_INTERFACE_ID(ICoreWebView2NavigationStartingEventHandler)
MOYUE_INTERFACE_ID(ICoreWebView2NewWindowRequestedEventHandler)
MOYUE_INTERFACE_ID(ICoreWebView2ExecuteScriptCompletedHandler)
MOYUE_INTERFACE_ID(ICoreWebView2ContextMenuRequestedEventHandler)
#undef MOYUE_INTERFACE_ID

template <typename T, typename U> Com<T> Query(U* object) {
    T* result = nullptr;
    if (object) object->QueryInterface(InterfaceId<T>(), reinterpret_cast<void**>(&result));
    return Com<T>(result);
}

std::wstring EnvironmentValue(const wchar_t* name) {
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (!needed) return {};
    std::wstring value(needed, L'\0');
    const DWORD copied = GetEnvironmentVariableW(name, value.data(), needed);
    value.resize(copied);
    return value;
}

void EnsureDirectory(const std::wstring& path) {
    if (path.empty() || GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 2) EnsureDirectory(path.substr(0, slash));
    CreateDirectoryW(path.c_str(), nullptr);
}

// User data (WebView2 profile, history, window state) lives under
// %LOCALAPPDATA% so the program also works when installed in a read-only
// folder.  MOYUE_DATA_DIR overrides this for portable use and for tests.
const std::wstring& DataDirectory() {
    static const std::wstring directory = [] {
        std::wstring result = EnvironmentValue(L"MOYUE_DATA_DIR");
        if (result.empty()) {
            const std::wstring local = EnvironmentValue(L"LOCALAPPDATA");
            result = local.empty() ? ModuleDirectory() + L"\\data" : local + L"\\MoYueMarkdown";
        }
        EnsureDirectory(result);
        return result;
    }();
    return directory;
}

bool Decode(UINT codePage, const std::string& bytes, std::wstring& output) {
    output.clear();
    if (bytes.empty()) return true;
    const int length = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, bytes.data(),
                                           static_cast<int>(bytes.size()), nullptr, 0);
    if (length <= 0) return false;
    output.assign(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(codePage, 0, bytes.data(), static_cast<int>(bytes.size()),
                        output.data(), length);
    return true;
}

bool ReadBytes(const std::wstring& path, std::string& bytes) {
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return false;
    bytes.assign((std::istreambuf_iterator<char>(file)), {});
    return true;
}

bool StripBom(std::string& bytes) {
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        bytes.erase(0, 3);
        return true;
    }
    return false;
}

// Small internal files (history, settings): empty when missing or malformed.
std::wstring ReadUtf8File(const std::wstring& path) {
    std::string bytes;
    if (!ReadBytes(path, bytes)) return {};
    StripBom(bytes);
    std::wstring result;
    Decode(CP_UTF8, bytes, result);
    return result;
}

enum class LoadStatus { Ok, Unreadable, BadEncoding };

struct LoadedText {
    std::wstring text;
    bool bom = false;
    bool crlf = false;
    bool legacyEncoding = false;  // not valid UTF-8; decoded as GB18030
};

// Loading must never turn an unreadable file into an empty document: saving
// that empty document would silently destroy the original.
LoadStatus LoadTextFile(const std::wstring& path, LoadedText& loaded) {
    std::string bytes;
    if (!ReadBytes(path, bytes)) return LoadStatus::Unreadable;
    loaded.bom = StripBom(bytes);
    loaded.crlf = bytes.find("\r\n") != std::string::npos;
    if (Decode(CP_UTF8, bytes, loaded.text)) return LoadStatus::Ok;
    if (Decode(54936, bytes, loaded.text)) { loaded.legacyEncoding = true; return LoadStatus::Ok; }
    return LoadStatus::BadEncoding;
}

// Write through a temporary file so that a crash or full disk cannot leave a
// truncated document behind.  Line endings and BOM follow the original file.
bool WriteTextFile(const std::wstring& path, const std::wstring& text, bool bom, bool crlf) {
    std::wstring normalized;
    normalized.reserve(text.size() + (crlf ? text.size() / 40 : 0));
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') continue;
        if (c == L'\n' && crlf) normalized += L'\r';
        normalized += c;
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, normalized.data(),
                                           static_cast<int>(normalized.size()), nullptr, 0, nullptr, nullptr);
    if (length < 0) return false;
    std::string bytes(static_cast<size_t>(length), '\0');
    if (length)
        WideCharToMultiByte(CP_UTF8, 0, normalized.data(), static_cast<int>(normalized.size()),
                            bytes.data(), length, nullptr, nullptr);
    const std::wstring temporary = path + L".moyue-tmp";
    {
        std::ofstream file(temporary.c_str(), std::ios::binary | std::ios::trunc);
        if (!file) return false;
        if (bom) {
            const unsigned char mark[] = {0xEF, 0xBB, 0xBF};
            file.write(reinterpret_cast<const char*>(mark), sizeof(mark));
        }
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.flush();
        if (!file.good()) { file.close(); DeleteFileW(temporary.c_str()); return false; }
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        return false;
    }
    return true;
}

std::wstring JsonString(const std::wstring& value) {
    std::wstring result = L"\"";
    for (wchar_t character : value) {
        switch (character) {
        case L'\\': result += L"\\\\"; break;
        case L'\"': result += L"\\\""; break;
        case L'\n': result += L"\\n"; break;
        case L'\r': result += L"\\r"; break;
        case L'\t': result += L"\\t"; break;
        default:
            if (character < 0x20) {
                wchar_t escaped[7]{};
                swprintf_s(escaped, L"\\u%04x", static_cast<unsigned>(character));
                result += escaped;
            } else result += character;
        }
    }
    result += L"\"";
    return result;
}

std::wstring DecodeJsonString(const std::wstring& json) {
    if (json.size() < 2 || json.front() != L'\"' || json.back() != L'\"') return json;
    std::wstring result;
    for (size_t i = 1; i + 1 < json.size(); ++i) {
        wchar_t c = json[i];
        if (c != L'\\' || i + 1 >= json.size() - 1) { result += c; continue; }
        c = json[++i];
        switch (c) {
        case L'n': result += L'\n'; break;
        case L'r': result += L'\r'; break;
        case L't': result += L'\t'; break;
        case L'b': result += L'\b'; break;
        case L'f': result += L'\f'; break;
        case L'\"': result += L'\"'; break;
        case L'\\': result += L'\\'; break;
        case L'/': result += L'/'; break;
        case L'u': {
            if (i + 4 >= json.size()) break;
            unsigned value = 0;
            bool valid = true;
            for (int digit = 0; digit < 4; ++digit) {
                const wchar_t h = json[++i];
                value *= 16;
                if (h >= L'0' && h <= L'9') value += h - L'0';
                else if (h >= L'a' && h <= L'f') value += h - L'a' + 10;
                else if (h >= L'A' && h <= L'F') value += h - L'A' + 10;
                else { valid = false; break; }
            }
            if (valid) result += static_cast<wchar_t>(value);
            break;
        }
        default: result += c; break;
        }
    }
    return result;
}

// Runs FormatCodeBlock over every fenced block of a Markdown document.
// Tracks fence character, length (>=3) and up to 3 leading spaces so nested
// fences (e.g. ````md containing ```js) are never split early.
std::wstring FormatFencedBlocks(const std::wstring& markdown, bool& changed) {
    changed = false;
    const std::wstring_view text(markdown);
    auto lineEnd = [&](size_t from) {
        const size_t newline = text.find(L'\n', from);
        return newline == std::wstring_view::npos ? text.size() : newline;
    };
    std::wstring output;
    size_t cursor = 0;
    while (cursor < text.size()) {
        const size_t end = lineEnd(cursor);
        const size_t next = end < text.size() ? end + 1 : end;
        const std::wstring_view line = text.substr(cursor, end - cursor);
        size_t indent = 0;
        while (indent < line.size() && line[indent] == L' ') ++indent;
        const bool isFenceStart = indent <= 3 && indent + 3 <= line.size() &&
            (line[indent] == L'`' || line[indent] == L'~');
        wchar_t fenceChar = isFenceStart ? line[indent] : 0;
        size_t fenceLen = 0;
        if (isFenceStart) {
            while (indent + fenceLen < line.size() && line[indent + fenceLen] == fenceChar) ++fenceLen;
        }
        const std::wstring_view rest = isFenceStart ? line.substr(indent + fenceLen) : std::wstring_view{};
        const bool validOpen = isFenceStart && fenceLen >= 3 &&
            !(fenceChar == L'`' && rest.find(L'`') != std::wstring_view::npos);
        if (!validOpen) {
            output.append(text.substr(cursor, next - cursor));
            cursor = next;
            continue;
        }
        const size_t infoStart = rest.find_first_not_of(L" \t");
        std::wstring language;
        if (infoStart != std::wstring_view::npos) {
            const size_t infoEnd = rest.find_first_of(L" \t\r", infoStart);
            language.assign(rest.substr(infoStart, infoEnd == std::wstring_view::npos ? rest.size() - infoStart : infoEnd - infoStart));
        }
        const size_t bodyStart = next;
        size_t close = bodyStart;
        while (close < text.size()) {
            const size_t closeEnd = lineEnd(close);
            const std::wstring_view closeLine = text.substr(close, closeEnd - close);
            size_t cIndent = 0;
            while (cIndent < closeLine.size() && closeLine[cIndent] == L' ') ++cIndent;
            size_t cLen = 0;
            if (cIndent <= 3) {
                while (cIndent + cLen < closeLine.size() && closeLine[cIndent + cLen] == fenceChar) ++cLen;
            }
            const std::wstring_view trailing = (cIndent <= 3 && cLen >= fenceLen) ? closeLine.substr(cIndent + cLen) : std::wstring_view{};
            const bool validClose = cIndent <= 3 && cLen >= fenceLen &&
                trailing.find_first_not_of(L" \t\r") == std::wstring_view::npos;
            if (validClose) break;
            if (closeEnd == text.size()) { close = text.size(); break; }
            close = closeEnd + 1;
        }
        if (close >= text.size()) { output.append(text.substr(cursor)); break; }
        const std::wstring body(text.substr(bodyStart, close - bodyStart));
        std::wstring formatted, message;
        output.append(text.substr(cursor, bodyStart - cursor));
        if (FormatCodeBlock(language, body, formatted, message) && formatted != body) {
            output += formatted;
            if (!formatted.empty() && formatted.back() != L'\n') output += L'\n';
            changed = true;
        } else output += body;
        cursor = close;
    }
    return output;
}

class WebViewApp;

template <typename Interface>
class ComCallbackBase : public Interface {
public:
    virtual ~ComCallbackBase() = default;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, InterfaceId<Interface>())) {
            *result = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = --references_;
        if (!remaining) delete this;
        return remaining;
    }
private:
    ULONG references_ = 1;
};

// Adapts a lambda to any WebView2 completion/event handler interface.  `Args`
// repeats the parameter types of that interface's Invoke method.
template <typename Interface, typename... Args>
class Callback final : public ComCallbackBase<Interface> {
public:
    explicit Callback(std::function<HRESULT(Args...)> callback) : callback_(std::move(callback)) {}
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override { return callback_(args...); }
private:
    std::function<HRESULT(Args...)> callback_;
};

// The returned reference is the caller's own; the API that receives the
// handler adds its own, so letting the result go out of scope is correct.
template <typename Interface, typename... Args, typename Function>
Com<Interface> MakeCallback(Function function) {
    return Com<Interface>(new Callback<Interface, Args...>(std::move(function)));
}
// The default browser context menu offers Reload, Print, Inspect and similar
// commands that make no sense (or lose data) in an editor.  Keep only the
// clipboard entries.
class ContextMenuHandler final : public ComCallbackBase<ICoreWebView2ContextMenuRequestedEventHandler> {
public:
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* args) override {
        ICoreWebView2ContextMenuItemCollection* items = nullptr;
        if (FAILED(args->get_MenuItems(&items)) || !items) return S_OK;
        UINT32 count = 0;
        items->get_Count(&count);
        for (UINT32 index = count; index > 0; --index) {
            ICoreWebView2ContextMenuItem* item = nullptr;
            if (FAILED(items->GetValueAtIndex(index - 1, &item)) || !item) continue;
            LPWSTR name = nullptr;
            bool keep = false;
            if (SUCCEEDED(item->get_Name(&name)) && name) {
                keep = !wcscmp(name, L"cut") || !wcscmp(name, L"copy") || !wcscmp(name, L"paste") ||
                       !wcscmp(name, L"pasteAsPlainText") || !wcscmp(name, L"selectAll");
                CoTaskMemFree(name);
            }
            item->Release();
            if (!keep) items->RemoveValueAtIndex(index - 1);
        }
        items->Release();
        return S_OK;
    }
};

// What to do once an asynchronous "save first" request has completed.
enum class AfterSave { None, Close, CloseTab, OpenPath, NewDocument };

struct TabState {
    int id = 0;
    std::wstring path, text;
    bool dirty = false, readOnly = false, loadFailed = false, hadBom = false, crlf = false, showWelcome = false;
    double scrollTop = 0;
};

class WebViewApp {
public:
    ~WebViewApp() {
        if (controller_) controller_->Close();
        if (webview_) webview_->Release();
        if (controller_) controller_->Release();
        if (environment_) environment_->Release();
        if (loader_) FreeLibrary(loader_);
    }

    bool Create(HINSTANCE instance, int show) {
        instance_ = instance;
        LoadHistory();
        theme_ = ReadTheme();
        tabs_.push_back(TabState{1, L"", L"", false, false, false, false, false, true, 0});
        activeTabId_ = 1;
        nextTabId_ = 2;
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = WindowProc;
        windowClass.hInstance = instance;
        windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(ID_APP_ICON));
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = kClassName;
        RegisterClassW(&windowClass);
        int x = CW_USEDEFAULT, y = CW_USEDEFAULT, width = 1320, height = 860;
        bool maximized = false;
        RestoreWindowRect(x, y, width, height, maximized);
        hwnd_ = CreateWindowExW(0, kClassName, kAppName, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                x, y, width, height, nullptr, BuildMenu(), instance, this);
        if (!hwnd_) return false;
        UpdateMenuState();
        // WebView2 is hosted inside this window, but Explorer still delivers
        // an HDROP to the top-level owner when it is explicitly registered.
        DragAcceptFiles(hwnd_, TRUE);
        ShowWindow(hwnd_, maximized ? SW_SHOWMAXIMIZED : show);
        UpdateWindow(hwnd_);
        StartWebView();
        return true;
    }

    // Opening either switches to the tab already holding this file or opens it in a tab
    // (reusing an empty clean welcome tab, otherwise adding a new tab).
    // Concurrent opens (e.g. dropping several files at once) are serialized so
    // outgoing tab snapshots never race each other.
    void OpenPath(const std::wstring& path) {
        if (path.empty()) return;
        openQueue_.push_back(NormalizePath(path));
        PumpOpenQueue();
    }
    void PumpOpenQueue() {
        if (openInFlight_ || openQueue_.empty()) return;
        const std::wstring next = openQueue_.front();
        openQueue_.erase(openQueue_.begin());
        for (const TabState& tab : tabs_) {
            if (!tab.path.empty() && _wcsicmp(tab.path.c_str(), next.c_str()) == 0) {
                openInFlight_ = true;
                SwitchToTab(tab.id, [this]() { openInFlight_ = false; PumpOpenQueue(); });
                return;
            }
        }
        openInFlight_ = true;
        LoadPath(next, false, [this]() { openInFlight_ = false; PumpOpenQueue(); });
    }

    void NewDocument() {
        if (openInFlight_) return;
        openInFlight_ = true;
        auto release = [this]() { openInFlight_ = false; PumpOpenQueue(); };
        CaptureOutgoingAndRun([this, release]() {
            SyncActiveTab();
            TabState fresh{nextTabId_++, L"", L"", false, false, false, false, false, false, 0};
            tabs_.push_back(std::move(fresh));
            ActivateTab(tabs_.back().id);
            QueueDocument();
            release();
        }, release);
    }

    void OnEnvironment(HRESULT result, ICoreWebView2Environment* environment) {
        if (FAILED(result) || !environment) { ShowRuntimeError(); return; }
        environment_ = environment; environment_->AddRef();
        auto handler = MakeCallback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
            [this](HRESULT hr, ICoreWebView2Controller* controller) { OnController(hr, controller); return S_OK; });
        environment_->CreateCoreWebView2Controller(hwnd_, handler.get());
    }

    void OnController(HRESULT result, ICoreWebView2Controller* controller) {
        if (FAILED(result) || !controller) { ShowRuntimeError(); return; }
        controller_ = controller; controller_->AddRef();
        controller_->get_CoreWebView2(&webview_);
        RECT bounds{}; GetClientRect(hwnd_, &bounds); controller_->put_Bounds(bounds);
        const double zoom = ReadZoom();
        if (zoom > 0.4 && zoom < 4.0) controller_->put_ZoomFactor(zoom);
        ICoreWebView2Settings* settings = nullptr;
        if (SUCCEEDED(webview_->get_Settings(&settings)) && settings) {
            Com<ICoreWebView2Settings> owned(settings);
            settings->put_IsStatusBarEnabled(FALSE);
            settings->put_AreDefaultContextMenusEnabled(TRUE);
            // F12, F5, Ctrl+R, Ctrl+P and friends must not reach the browser:
            // a refresh discards the unsaved document.
            settings->put_AreDevToolsEnabled(FALSE);
            settings->put_IsBuiltInErrorPageEnabled(FALSE);
            if (auto settings3 = Query<ICoreWebView2Settings3>(settings))
                settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
        }
        EventRegistrationToken token{};
        webview_->add_WebMessageReceived(MakeCallback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
            [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) { OnMessage(args); return S_OK; }).get(), &token);
        webview_->add_NavigationStarting(MakeCallback<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>(
            [this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) { OnNavigation(args); return S_OK; }).get(), &token);
        webview_->add_NewWindowRequested(MakeCallback<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(
            [this](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) { OnNewWindow(args); return S_OK; }).get(), &token);
        if (auto webview11 = Query<ICoreWebView2_11>(webview_))
            webview11->add_ContextMenuRequested(Com<ContextMenuHandler>(new ContextMenuHandler()).get(), &token);
        if (auto webview3 = Query<ICoreWebView2_3>(webview_)) {
            const std::wstring assets = ModuleDirectory() + L"\\web";
            webview3->SetVirtualHostNameToFolderMapping(L"moyue.local", assets.c_str(),
                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
            webview3->SetVirtualHostNameToFolderMapping(L"document.local", ModuleDirectory().c_str(),
                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
        }
        // Command-line documents are loaded before the asynchronous WebView
        // controller exists; map their folder now so relative images work on
        // the first render as well as after File > Open.
        if (!path_.empty()) MapDocumentFolder();
        // The shell URL carries the modification time of index.html.  An
        // updated build gets a fresh URL while an unchanged build reuses the
        // browser's cached (and already compiled) page.
        const std::wstring shellUrl = L"https://moyue.local/index.html?v=" + ShellVersion();
        webview_->Navigate(shellUrl.c_str());
    }

    void OnMessage(ICoreWebView2WebMessageReceivedEventArgs* args) {
        LPWSTR raw = nullptr;
        if (FAILED(args->TryGetWebMessageAsString(&raw)) || !raw) return;
        const std::wstring message(raw); CoTaskMemFree(raw);
        if (message == L"ready") {
            pageReady_ = true;
            // Always defer the first payload as well. ExecuteScript invoked
            // re-entrantly from WebMessageReceived is not reliably delivered
            // by WebView2, which previously made a fresh window lose history.
            QueueDocument();
            return;
        }
        // The editor only announces *that* it changed.  The full text is
        // requested from it when a save needs it, which keeps typing cheap
        // and avoids holding a second copy of the document here.
        if (message == L"dirty") {
            if (!readOnly_ && !loadFailed_ && !dirty_) { dirty_ = true; SyncActiveTab(); UpdateTitle(); PushTabs(); }
            return;
        }
        if (message == L"exit-readonly") {
            readOnly_ = false; SyncActiveTab(); PushTabs(); UpdateMenuState();
            return;
        }
        if (message == L"load-failed") {
            // Saving is disabled in the page for this document, so the file on
            // disk cannot be overwritten with a half-loaded editor state.
            loadFailed_ = true; dirty_ = false; SyncActiveTab(); UpdateTitle(); UpdateMenuState();
            Notify(L"warning", L"无法载入此文档", L"文档中包含编辑器暂无法处理的内容。为保护原文件，本次已禁止保存。");
            return;
        }
        if (message.rfind(L"dialog-result:", 0) == 0) {
            const std::wstring payload = message.substr(std::size(L"dialog-result:") - 1);
            const size_t colon = payload.find(L':');
            if (colon != std::wstring::npos) {
                const int id = _wtoi(payload.substr(0, colon).c_str());
                const std::wstring action = payload.substr(colon + 1);
                const auto it = dialogCallbacks_.find(id);
                if (it != dialogCallbacks_.end()) {
                    auto callback = std::move(it->second);
                    dialogCallbacks_.erase(it);
                    if (callback) callback(action);
                }
            }
            return;
        }
        if (message.rfind(L"export-html-ready:", 0) == 0) {
            const std::wstring target = pendingExportPath_;
            pendingExportPath_.clear();
            if (!target.empty() && !WriteTextFile(target, message.substr(std::size(L"export-html-ready:") - 1), false, false))
                Notify(L"error", L"导出 HTML 失败", L"没能写入目标文件，请检查路径、权限和磁盘空间。");
            return;
        }
        constexpr wchar_t format[] = L"format-code:";
        constexpr wchar_t command[] = L"command:";
        constexpr wchar_t history[] = L"open-history:";
        if (message.rfind(format, 0) == 0) {
            if (readOnly_ || loadFailed_ || showWelcome_) return;
            markdown_ = message.substr(std::size(format) - 1);
            bool changedCode = false;
            const std::wstring formatted = FormatFencedBlocks(markdown_, changedCode);
            if (changedCode) {
                dirty_ = true; SyncActiveTab();
                Execute(L"window.Moyue.setMarkdown(" + JsonString(formatted) + L");");
                UpdateTitle(); PushTabs();
            }
            markdown_.clear(); markdown_.shrink_to_fit();
        } else if (message.rfind(L"theme:", 0) == 0) {
            theme_ = message.substr(std::size(L"theme:") - 1) == L"dark" ? L"dark" : L"light";
            WritePrivateProfileStringW(L"View", L"Theme", theme_.c_str(), SettingsPath().c_str());
        } else if (message.rfind(L"list-dir-root:", 0) == 0) {
            SendDirListing(message.substr(std::size(L"list-dir-root:") - 1), true);
        } else if (message.rfind(L"list-dir:", 0) == 0) {
            const std::wstring dir = message.substr(std::size(L"list-dir:") - 1);
            SendDirListing(dir.empty() ? (path_.empty() ? L"" : ParentDirectory(path_)) : dir, dir.empty());
        } else if (message.rfind(L"switch-tab:", 0) == 0) {
            SwitchToTab(_wtoi(message.substr(std::size(L"switch-tab:") - 1).c_str()));
        } else if (message.rfind(L"close-tab:", 0) == 0) {
            CloseTab(_wtoi(message.substr(std::size(L"close-tab:") - 1).c_str()));
        } else if (message.rfind(L"open-link:", 0) == 0) {
            // Ctrl+click on a link in the document.
            const std::wstring uri = message.substr(std::size(L"open-link:") - 1);
            if (!OpenMarkdownUri(uri) && !IsInternalUri(uri)) OpenExternal(uri);
        } else if (message.rfind(L"save-image:", 0) == 0) {
            SaveImage(message.substr(std::size(L"save-image:") - 1));
        } else if (message.rfind(history, 0) == 0) {
            // History is rendered in the local WebView UI, but native code
            // remains responsible for reading and opening the chosen path.
            const std::wstring path = message.substr(std::size(history) - 1);
            if (!path.empty()) OpenPath(path);
        } else if (message.rfind(command, 0) == 0) {
            const std::wstring action = message.substr(std::size(command) - 1);
            if (action == L"save") Save(false);
            else if (action == L"save-as") Save(true);
            else if (action == L"open") OpenDialog();
            else if (action == L"new") NewDocument();
            else if (action == L"next-tab") CycleTab(1);
            else if (action == L"prev-tab") CycleTab(-1);
            else if (action == L"print") PrintDocument();
            else if (action == L"zoom-in") Zoom(0.1);
            else if (action == L"zoom-out") Zoom(-0.1);
            else if (action == L"zoom-reset") Zoom(0.0);
        }
    }

    // Result of window.Moyue.getMarkdownForSave(): the document text to write.
    void OnSaveScript(HRESULT result, LPCWSTR json) {
        // A failed or non-string result (e.g. the page is gone or refuses to
        // export) must never be written to disk as if it were the document.
        if (FAILED(result) || !json || json[0] != L'"') {
            afterSave_ = AfterSave::None;
            Notify(L"error", L"暂未保存", L"没能从编辑器读取到当前内容，原文件不会被改动。");
            return;
        }
        markdown_ = DecodeJsonString(json);
        SaveCurrentText();
    }

    void OnNavigation(ICoreWebView2NavigationStartingEventArgs* args) {
        LPWSTR raw = nullptr;
        if (SUCCEEDED(args->get_Uri(&raw)) && raw) {
            const std::wstring uri(raw);
            CoTaskMemFree(raw);
            if (OpenMarkdownUri(uri)) { args->put_Cancel(TRUE); return; }
            // Never let a link replace the editor page: that would drop the
            // document.  Hand web links to the default browser instead.
            if (!IsInternalUri(uri)) {
                args->put_Cancel(TRUE);
                OpenExternal(uri);
            }
        }
    }

    void OnNewWindow(ICoreWebView2NewWindowRequestedEventArgs* args) {
        LPWSTR raw = nullptr;
        if (SUCCEEDED(args->get_Uri(&raw)) && raw) {
            const std::wstring uri(raw);
            CoTaskMemFree(raw);
            args->put_Handled(TRUE);
            if (!OpenMarkdownUri(uri) && !IsInternalUri(uri)) OpenExternal(uri);
        }
    }

    void Resize() {
        if (!controller_) return;
        RECT bounds{}; GetClientRect(hwnd_, &bounds); controller_->put_Bounds(bounds);
    }

    void Command(WORD command) {
        switch (command) {
        case IDM_NEW: NewDocument(); break;
        case IDM_OPEN: OpenDialog(); break;
        case IDM_SAVE: Save(false); break;
        case IDM_SAVE_AS: Save(true); break;
        case IDM_EXIT: SendMessageW(hwnd_, WM_CLOSE, 0, 0); break;
        case IDM_UNDO: Execute(L"window.Moyue.undo();"); break;
        case IDM_REDO: Execute(L"window.Moyue.redo();"); break;
        case IDM_CUT: Execute(L"document.execCommand('cut');"); break;
        case IDM_COPY: Execute(L"document.execCommand('copy');"); break;
        case IDM_PASTE: PasteFromClipboard(); break;
        case IDM_SELECT_ALL: Execute(L"document.execCommand('selectAll');"); break;
        case IDM_FIND: Execute(L"window.Moyue.find();"); break;
        case IDM_FORMAT_CODE:
            if (!readOnly_ && !loadFailed_ && !showWelcome_)
                Execute(L"chrome.webview.postMessage('format-code:'+window.Moyue.getMarkdown());");
            break;
        case IDM_PRINT: PrintDocument(); break;
        case IDM_EXPORT_PDF: ExportPdf(); break;
        case IDM_EXPORT_HTML: ExportHtml(); break;
        case IDM_TOGGLE_OUTLINE: Execute(L"window.Moyue.toggleOutline();"); break;
        case IDM_TOGGLE_THEME: Execute(L"window.Moyue.toggleTheme();"); break;
        case IDM_ZOOM_IN: Zoom(0.1); break;
        case IDM_ZOOM_OUT: Zoom(-0.1); break;
        case IDM_ZOOM_RESET: Zoom(0.0); break;
        case IDM_RELOAD:
            if (!path_.empty()) {
                if (!dirty_) LoadPath(path_, true);
                else PromptUnsaved(path_, [this](const std::wstring& action) {
                    if (action == L"discard") LoadPath(path_, true);
                    else if (action == L"save") { afterSave_ = AfterSave::OpenPath; pendingPath_ = path_; Save(false); }
                });
            }
            break;
        case IDM_ABOUT:
            ShowDialog(L"about", L"墨阅 Markdown",
                       L"轻巧、流畅的本地 Markdown 查看与编辑器。\n基于 Win32 + WebView2 与 TOAST UI Editor 构建。",
                       L"[{\"id\":\"ok\",\"label\":\"好的\",\"style\":\"primary\"}]", {});
            break;
        }
    }

    void BeginCloseAll() {
        if (closingPromptActive_) return;
        SyncActiveTab();
        int dirtyIndex = -1;
        if (dirty_) dirtyIndex = FindTabIndex(activeTabId_);
        else {
            for (size_t i = 0; i < tabs_.size(); ++i)
                if (tabs_[i].dirty) { dirtyIndex = static_cast<int>(i); break; }
        }
        if (dirtyIndex < 0) { DestroyWindow(hwnd_); return; }
        const int tabId = tabs_[dirtyIndex].id;
        const std::wstring tabPath = tabs_[dirtyIndex].path;
        closingPromptActive_ = true;
        PromptUnsaved(tabPath, [this, tabId](const std::wstring& action) {
            closingPromptActive_ = false;
            if (action == L"cancel") return;
            const int idx = FindTabIndex(tabId);
            if (idx < 0) { BeginCloseAll(); return; }
            if (action == L"discard") {
                tabs_[idx].dirty = false;
                if (tabId == activeTabId_) dirty_ = false;
                BeginCloseAll();
                return;
            }
            if (tabId == activeTabId_) {
                afterSave_ = AfterSave::Close;
                Save(false);
                return;
            }
            std::wstring target = tabs_[idx].path;
            const std::wstring name = target.empty() ? std::wstring(L"未命名文档") : FileName(target);
            if (target.empty() && !PromptSavePath(target)) return;
            if (!WriteTextFile(target, tabs_[idx].text, tabs_[idx].hadBom, tabs_[idx].crlf)) {
                Notify(L"error", L"保存失败", L"没能保存 " + name + L"，请检查路径、权限和磁盘空间。");
                return;
            }
            tabs_[idx].path = target; tabs_[idx].dirty = false;
            tabs_[idx].text.clear(); tabs_[idx].text.shrink_to_fit();
            RememberHistory(target);
            BeginCloseAll();
        });
    }

    void SaveWindowState() {
        if (!hwnd_) return;
        WINDOWPLACEMENT placement{}; placement.length = sizeof(placement);
        if (!GetWindowPlacement(hwnd_, &placement)) return;
        const RECT& r = placement.rcNormalPosition;
        const std::wstring file = SettingsPath();
        auto put = [&](const wchar_t* key, const std::wstring& value) {
            WritePrivateProfileStringW(L"Window", key, value.c_str(), file.c_str());
        };
        put(L"Left", std::to_wstring(r.left)); put(L"Top", std::to_wstring(r.top));
        put(L"Width", std::to_wstring(r.right - r.left)); put(L"Height", std::to_wstring(r.bottom - r.top));
        put(L"Maximized", placement.showCmd == SW_SHOWMAXIMIZED ? L"1" : L"0");
        double zoom = 1.0;
        if (controller_ && SUCCEEDED(controller_->get_ZoomFactor(&zoom)))
            WritePrivateProfileStringW(L"View", L"Zoom", std::to_wstring(zoom).c_str(), file.c_str());
        WritePrivateProfileStringW(L"View", L"Theme", theme_.c_str(), file.c_str());
    }

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        WebViewApp* app = reinterpret_cast<WebViewApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            app = static_cast<WebViewApp*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
            app->hwnd_ = hwnd;
        }
        if (!app) return DefWindowProcW(hwnd, message, wParam, lParam);
        switch (message) {
        case WM_SIZE: app->Resize(); return 0;
        case WM_COMMAND: app->Command(LOWORD(wParam)); return 0;
        case WM_DROPFILES: app->OpenDroppedFile(reinterpret_cast<HDROP>(wParam)); return 0;
        case kSendDocumentMessage: app->FlushDocument(); return 0;
        case WM_CLOSE: app->BeginCloseAll(); return 0;
        case WM_DESTROY: app->SaveWindowState(); PostQuitMessage(0); return 0;
        default: return DefWindowProcW(hwnd, message, wParam, lParam);
        }
    }

    HMENU BuildMenu() {
        HMENU menu = CreateMenu();
        HMENU file = CreatePopupMenu();
        AppendMenuW(file, MF_STRING, IDM_NEW, L"新建(&N)\tCtrl+N");
        AppendMenuW(file, MF_STRING, IDM_OPEN, L"打开(&O)\tCtrl+O");
        AppendMenuW(file, MF_STRING, IDM_SAVE, L"保存(&S)\tCtrl+S");
        AppendMenuW(file, MF_STRING, IDM_SAVE_AS, L"另存为(&A)\tCtrl+Shift+S");
        AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(file, MF_STRING, IDM_EXPORT_HTML, L"导出为 HTML(&H)…");
        AppendMenuW(file, MF_STRING, IDM_EXPORT_PDF, L"导出为 PDF(&D)…");
        AppendMenuW(file, MF_STRING, IDM_PRINT, L"打印(&P)…\tCtrl+P");
        AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(file, MF_STRING, IDM_EXIT, L"退出(&X)");
        HMENU edit = CreatePopupMenu();
        AppendMenuW(edit, MF_STRING, IDM_UNDO, L"撤销\tCtrl+Z");
        AppendMenuW(edit, MF_STRING, IDM_REDO, L"重做\tCtrl+Y");
        AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(edit, MF_STRING, IDM_CUT, L"剪切\tCtrl+X");
        AppendMenuW(edit, MF_STRING, IDM_COPY, L"复制\tCtrl+C");
        AppendMenuW(edit, MF_STRING, IDM_PASTE, L"粘贴\tCtrl+V");
        AppendMenuW(edit, MF_STRING, IDM_SELECT_ALL, L"全选\tCtrl+A");
        AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(edit, MF_STRING, IDM_FIND, L"查找\tCtrl+F");
        AppendMenuW(edit, MF_STRING, IDM_FORMAT_CODE, L"格式化代码块\tCtrl+Alt+L");
        HMENU view = CreatePopupMenu();
        AppendMenuW(view, MF_STRING, IDM_TOGGLE_OUTLINE, L"显示/隐藏侧栏");
        AppendMenuW(view, MF_STRING, IDM_TOGGLE_THEME, L"切换深色模式");
        AppendMenuW(view, MF_STRING, IDM_ZOOM_IN, L"放大\tCtrl++");
        AppendMenuW(view, MF_STRING, IDM_ZOOM_OUT, L"缩小\tCtrl+-");
        AppendMenuW(view, MF_STRING, IDM_ZOOM_RESET, L"实际大小\tCtrl+0");
        AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(view, MF_STRING, IDM_RELOAD, L"重新载入文件");
        HMENU help = CreatePopupMenu(); AppendMenuW(help, MF_STRING, IDM_ABOUT, L"关于");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"文件(&F)");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(edit), L"编辑(&E)");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(view), L"视图(&V)");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), L"帮助(&H)");
        return menu;
    }

    void StartWebView() {
        const std::wstring loaderPath = ModuleDirectory() + L"\\WebView2Loader.dll";
        loader_ = LoadLibraryW(loaderPath.c_str());
        if (!loader_) { ShowRuntimeError(); return; }
        const auto create = reinterpret_cast<CreateEnvironment>(GetProcAddress(loader_, "CreateCoreWebView2EnvironmentWithOptions"));
        if (!create) { ShowRuntimeError(); return; }
        std::wstring arguments = EnvironmentValue(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS");
        std::wstring lean = kLeanBrowserArguments;
        if (EnvironmentValue(L"MOYUE_GPU") != L"1") lean += L" --disable-gpu";
        SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS",
                                (arguments.empty() ? lean : arguments + L" " + lean).c_str());
        const std::wstring dataFolder = DataDirectory() + L"\\WebView2Data";
        auto handler = MakeCallback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
            [this](HRESULT hr, ICoreWebView2Environment* environment) { OnEnvironment(hr, environment); return S_OK; });
        if (FAILED(create(nullptr, dataFolder.c_str(), nullptr, handler.get()))) ShowRuntimeError();
    }

    void Execute(const std::wstring& script) { if (webview_) webview_->ExecuteScript(script.c_str(), nullptr); }

    // ---- printing and export ---------------------------------------------------
    // Save dialog for an export; empty when cancelled.
    std::wstring ExportTarget(const wchar_t* filter, const wchar_t* extension) {
        std::vector<wchar_t> target(32768, L'\0');
        std::wstring stem = path_.empty() ? std::wstring(L"未命名") : FileName(path_);
        const size_t dot = stem.find_last_of(L'.');
        if (dot != std::wstring::npos) stem.resize(dot);
        wcsncpy_s(target.data(), target.size(), (stem + L"." + extension).c_str(), _TRUNCATE);
        OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = hwnd_;
        dialog.lpstrFilter = filter; dialog.lpstrFile = target.data(); dialog.nMaxFile = static_cast<DWORD>(target.size());
        dialog.lpstrDefExt = extension; dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!path_.empty()) { static std::wstring initial; initial = ParentDirectory(path_); dialog.lpstrInitialDir = initial.c_str(); }
        return GetSaveFileNameW(&dialog) ? std::wstring(target.data()) : std::wstring();
    }

    void ShowDialog(const std::wstring& kind, const std::wstring& title, const std::wstring& message,
                    const std::wstring& buttonsJson, std::function<void(const std::wstring&)> callback) {
        const int id = nextDialogId_++;
        if (callback) dialogCallbacks_[id] = std::move(callback);
        const std::wstring script = L"if(window.Moyue)window.Moyue.showDialog({id:" + std::to_wstring(id) +
            L",kind:" + JsonString(kind) + L",title:" + JsonString(title) +
            L",message:" + JsonString(message) + L",buttons:" + buttonsJson + L"});";
        if (pageReady_ && webview_ && !documentPending_) Execute(script);
        else queuedDialogs_.push_back(script);
    }
    void FlushDialogs() {
        if (!pageReady_ || !webview_ || queuedDialogs_.empty()) return;
        std::vector<std::wstring> batch;
        batch.swap(queuedDialogs_);
        for (const std::wstring& script : batch) Execute(script);
    }
    void Notify(const std::wstring& kind, const std::wstring& title, const std::wstring& message) {
        ShowDialog(kind, title, message, L"[{\"id\":\"ok\",\"label\":\"知道了\",\"style\":\"primary\"}]", {});
    }
    void PromptUnsaved(const std::wstring& path, std::function<void(const std::wstring&)> callback) {
        const std::wstring name = path.empty() ? std::wstring(L"未命名文档") : FileName(path);
        ShowDialog(L"question", L"未保存的修改", name + L" 有尚未保存的改动，关闭前要保存吗？",
                   L"[{\"id\":\"cancel\",\"label\":\"取消\",\"style\":\"secondary\"},"
                   L"{\"id\":\"discard\",\"label\":\"不保存\",\"style\":\"danger\"},"
                   L"{\"id\":\"save\",\"label\":\"保存\",\"style\":\"primary\"}]",
                   std::move(callback));
    }

    void PrintDocument() {
        if (auto webview16 = Query<ICoreWebView2_16>(webview_)) webview16->ShowPrintUI(COREWEBVIEW2_PRINT_DIALOG_KIND_BROWSER);
        else Notify(L"info", L"暂时无法打印", L"当前 WebView2 运行时不支持打印，请更新 Microsoft Edge WebView2 Runtime。");
    }

    void ExportPdf() {
        auto webview7 = Query<ICoreWebView2_7>(webview_);
        if (!webview7) { Notify(L"info", L"暂时无法导出 PDF", L"当前 WebView2 运行时不支持导出 PDF，请更新运行时后再试。"); return; }
        const std::wstring target = ExportTarget(L"PDF 文件 (*.pdf)\0*.pdf\0", L"pdf");
        if (target.empty()) return;
        auto handler = MakeCallback<ICoreWebView2PrintToPdfCompletedHandler, HRESULT, BOOL>(
            [this](HRESULT hr, BOOL ok) {
                if (FAILED(hr) || !ok) Notify(L"error", L"导出 PDF 失败", L"没能生成 PDF 文件，请检查路径、权限和磁盘空间。");
                return S_OK;
            });
        webview7->PrintToPdf(target.c_str(), nullptr, handler.get());
    }

    void ExportHtml() {
        if (!webview_) return;
        const std::wstring target = ExportTarget(L"HTML 文件 (*.html)\0*.html\0", L"html");
        if (target.empty()) return;
        pendingExportPath_ = target;
        const std::wstring title = path_.empty() ? std::wstring(kAppName) : FileName(path_);
        Execute(L"window.Moyue.exportHtmlWithFonts(" + JsonString(title) + L");");
    }

    // A pasted or dropped image arrives as "<id>:<extension>:<base64>".  It is stored in
    // <document>.assets\ next to the document and reported back as a relative path.
    static bool DecodeBase64(const std::wstring& text, std::string& bytes) {
        auto value = [](wchar_t c) -> int {
            if (c >= L'A' && c <= L'Z') return c - L'A';
            if (c >= L'a' && c <= L'z') return c - L'a' + 26;
            if (c >= L'0' && c <= L'9') return c - L'0' + 52;
            return c == L'+' ? 62 : c == L'/' ? 63 : -1;
        };
        unsigned buffer = 0; int bits = 0;
        for (wchar_t c : text) {
            if (c == L'=') break;
            const int v = value(c);
            if (v < 0) return false;
            buffer = (buffer << 6) | static_cast<unsigned>(v); bits += 6;
            if (bits >= 8) { bits -= 8; bytes += static_cast<char>((buffer >> bits) & 0xFF); }
        }
        return !bytes.empty();
    }
    void SaveImage(const std::wstring& payload) {
        const size_t first = payload.find(L':'), second = first == std::wstring::npos ? first : payload.find(L':', first + 1);
        if (second == std::wstring::npos) return;
        const std::wstring id = payload.substr(0, first);
        auto reply = [&](const std::wstring& argument) { Execute(L"window.Moyue.imageSaved(" + id + L"," + argument + L");"); };
        std::wstring extension = payload.substr(first + 1, second - first - 1);
        static const wchar_t* allowed[] = {L"png", L"jpg", L"gif", L"webp", L"bmp"};
        if (std::none_of(std::begin(allowed), std::end(allowed), [&](const wchar_t* item) { return extension == item; })) extension = L"png";
        std::string bytes;
        if (path_.empty() || !DecodeBase64(payload.substr(second + 1), bytes)) { reply(L"null"); return; }
        std::wstring stem = FileName(path_);
        if (const size_t dot = stem.find_last_of(L'.'); dot != std::wstring::npos) stem.resize(dot);
        const std::wstring folderName = stem + L".assets", folder = ParentDirectory(path_) + L"\\" + folderName;
        EnsureDirectory(folder);
        SYSTEMTIME now{}; GetLocalTime(&now);
        wchar_t stamp[32]{};
        swprintf_s(stamp, L"%04u%02u%02u-%02u%02u%02u-%03llu", now.wYear, now.wMonth, now.wDay,
                   now.wHour, now.wMinute, now.wSecond, static_cast<unsigned long long>(GetTickCount64() % 1000));
        const std::wstring name = std::wstring(L"image-") + stamp + L"-" + id + L"." + extension;
        std::ofstream file((folder + L"\\" + name).c_str(), std::ios::binary | std::ios::trunc);
        if (!file) { reply(L"null"); return; }
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        reply(JsonString(folderName + L"/" + name));
    }

    // File > Paste cannot use execCommand('paste'), which WebView2 blocks.
    // Give the page focus and send the ordinary Ctrl+V keystroke instead.
    void PasteFromClipboard() {
        if (!controller_) return;
        controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        INPUT keys[4]{};
        for (INPUT& key : keys) key.type = INPUT_KEYBOARD;
        keys[0].ki.wVk = VK_CONTROL;
        keys[1].ki.wVk = 'V';
        keys[2].ki.wVk = 'V'; keys[2].ki.dwFlags = KEYEVENTF_KEYUP;
        keys[3].ki.wVk = VK_CONTROL; keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(4, keys, sizeof(INPUT));
    }

    void Zoom(double delta) {
        if (!controller_) return;
        double zoom = 1.0;
        controller_->get_ZoomFactor(&zoom);
        zoom = delta == 0.0 ? 1.0 : (std::min)(3.0, (std::max)(0.5, zoom + delta));
        controller_->put_ZoomFactor(zoom);
    }

    static bool IsInternalUri(const std::wstring& uri) {
        return StartsWith(uri, L"https://moyue.local/") || StartsWith(uri, L"https://document.local/") ||
               uri == L"about:blank";
    }

    static void OpenExternal(const std::wstring& uri) {
        // Only web links; never launch arbitrary local files from a document.
        if (StartsWith(uri, L"https://") || StartsWith(uri, L"http://") || StartsWith(uri, L"mailto:"))
            ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    std::wstring ShellVersion() const {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        const std::wstring index = ModuleDirectory() + L"\\web\\index.html";
        if (!GetFileAttributesExW(index.c_str(), GetFileExInfoStandard, &info))
            return L"0";
        ULARGE_INTEGER stamp{};
        stamp.LowPart = info.ftLastWriteTime.dwLowDateTime;
        stamp.HighPart = info.ftLastWriteTime.dwHighDateTime;
        return std::to_wstring(stamp.QuadPart) + L"-" + std::to_wstring(info.nFileSizeLow);
    }

    // ---- persisted user state ------------------------------------------------
    std::wstring HistoryPath() const { return DataDirectory() + L"\\history.txt"; }
    std::wstring SettingsPath() const { return DataDirectory() + L"\\settings.ini"; }

    double ReadZoom() const {
        wchar_t value[32]{};
        GetPrivateProfileStringW(L"View", L"Zoom", L"1", value, 32, SettingsPath().c_str());
        return _wtof(value);
    }

    std::wstring ReadTheme() const {
        wchar_t value[32]{};
        GetPrivateProfileStringW(L"View", L"Theme", L"light", value, 32, SettingsPath().c_str());
        return std::wstring(value) == L"dark" ? L"dark" : L"light";
    }

    void RestoreWindowRect(int& x, int& y, int& width, int& height, bool& maximized) const {
        const std::wstring file = SettingsPath();
        const int w = GetPrivateProfileIntW(L"Window", L"Width", 0, file.c_str());
        const int h = GetPrivateProfileIntW(L"Window", L"Height", 0, file.c_str());
        if (w < 480 || h < 320) return;
        RECT rect{};
        rect.left = GetPrivateProfileIntW(L"Window", L"Left", 0, file.c_str());
        rect.top = GetPrivateProfileIntW(L"Window", L"Top", 0, file.c_str());
        rect.right = rect.left + w; rect.bottom = rect.top + h;
        // Ignore a saved position that is no longer on any monitor.
        if (!MonitorFromRect(&rect, MONITOR_DEFAULTTONULL)) return;
        x = rect.left; y = rect.top; width = w; height = h;
        maximized = GetPrivateProfileIntW(L"Window", L"Maximized", 0, file.c_str()) != 0;
    }

    void LoadHistory() {
        history_.clear();
        std::wstring saved = ReadUtf8File(HistoryPath());
        if (saved.empty()) saved = ReadUtf8File(ModuleDirectory() + L"\\history.txt");  // pre-upgrade location
        std::wistringstream lines(saved);
        for (std::wstring entry; history_.size() < 15 && std::getline(lines, entry); ) {
            if (!entry.empty() && entry.back() == L'\r') entry.pop_back();
            entry = NormalizePath(entry);
            if (!entry.empty() && std::find_if(history_.begin(), history_.end(), [&](const std::wstring& existing) { return _wcsicmp(existing.c_str(), entry.c_str()) == 0; }) == history_.end())
                history_.push_back(entry);
        }
    }
    void SaveHistory() const {
        std::wstring saved;
        for (const std::wstring& entry : history_) {
            if (!saved.empty()) saved += L"\n";
            saved += entry;
        }
        WriteTextFile(HistoryPath(), saved, false, false);
    }
    void RememberHistory(const std::wstring& path) {
        if (path.empty()) return;
        const std::wstring normalized = NormalizePath(path);
        history_.erase(std::remove_if(history_.begin(), history_.end(), [&](const std::wstring& existing) { return _wcsicmp(existing.c_str(), normalized.c_str()) == 0; }), history_.end());
        history_.insert(history_.begin(), normalized);
        if (history_.size() > 15) history_.resize(15);
        SaveHistory();
    }
    std::wstring HistoryJson() const {
        std::wstring json = L"[";
        for (size_t index = 0; index < history_.size(); ++index) {
            if (index) json += L",";
            json += JsonString(history_[index]);
        }
        return json + L"]";
    }

    // ---- tabs & directory tree -----------------------------------------------
    int FindTabIndex(int id) const {
        for (size_t i = 0; i < tabs_.size(); ++i)
            if (tabs_[i].id == id) return static_cast<int>(i);
        return -1;
    }
    void SyncActiveTab() {
        const int idx = FindTabIndex(activeTabId_);
        if (idx < 0) return;
        TabState& tab = tabs_[idx];
        tab.path = path_; tab.dirty = dirty_; tab.readOnly = readOnly_; tab.loadFailed = loadFailed_;
        tab.hadBom = hadBom_; tab.crlf = crlf_; tab.showWelcome = showWelcome_;
        tab.scrollTop = scrollTop_;
    }
    void ActivateTab(int id) {
        const int idx = FindTabIndex(id);
        if (idx < 0) return;
        activeTabId_ = id;
        const TabState& tab = tabs_[idx];
        path_ = tab.path; dirty_ = tab.dirty; readOnly_ = tab.readOnly; loadFailed_ = tab.loadFailed;
        hadBom_ = tab.hadBom; crlf_ = tab.crlf; showWelcome_ = tab.showWelcome;
        scrollTop_ = tab.scrollTop;
        UpdateTitle();
        if (!path_.empty()) MapDocumentFolder();
    }
    void UpdateMenuState() {
        if (!hwnd_) return;
        HMENU menu = GetMenu(hwnd_);
        if (!menu) return;
        auto enable = [&](UINT id, bool on) { EnableMenuItem(menu, id, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED)); };
        const bool editable = !readOnly_ && !loadFailed_ && !showWelcome_;
        enable(IDM_SAVE, editable);
        enable(IDM_SAVE_AS, editable);
        enable(IDM_UNDO, editable);
        enable(IDM_REDO, editable);
        enable(IDM_CUT, editable);
        enable(IDM_PASTE, editable);
        enable(IDM_FORMAT_CODE, editable);
        enable(IDM_RELOAD, !path_.empty());
    }
    std::wstring TabsJson() {
        SyncActiveTab();
        std::wstring json = L"[";
        for (size_t i = 0; i < tabs_.size(); ++i) {
            if (i) json += L",";
            const TabState& tab = tabs_[i];
            const std::wstring title = tab.path.empty() ? std::wstring(L"未命名") : FileName(tab.path);
            json += L"{\"id\":" + std::to_wstring(tab.id) + L",\"title\":" + JsonString(title) +
                    L",\"path\":" + JsonString(tab.path) + L",\"dirty\":" + (tab.dirty ? L"true" : L"false") +
                    L",\"readOnly\":" + (tab.readOnly ? L"true" : L"false") + L"}";
        }
        return json + L"]";
    }
    void PushTabs() {
        if (webview_ && pageReady_)
            Execute(L"if(window.Moyue)window.Moyue.setTabs(" + TabsJson() + L"," + std::to_wstring(activeTabId_) + L");");
    }
    void CaptureOutgoingAndRun(std::function<void()> next, std::function<void()> onAbort = {}) {
        SyncActiveTab();
        const bool needSnapshot = pageReady_ && webview_ && !showWelcome_ && !readOnly_ && !loadFailed_ && (dirty_ || path_.empty());
        if (!needSnapshot) { next(); return; }
        const int outgoingId = activeTabId_;
        auto handler = MakeCallback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>(
            [this, outgoingId, next = std::move(next), onAbort = std::move(onAbort)](HRESULT hr, LPCWSTR json) {
                const int idx = FindTabIndex(outgoingId);
                if (FAILED(hr) || !json || json[0] != L'"') {
                    if (idx >= 0 && tabs_[idx].dirty) {
                        Notify(L"error", L"已取消切换", L"没能读取当前标签页内容，为保护未保存的修改已留在当前页面。");
                        if (onAbort) onAbort();
                        return S_OK;
                    }
                    next();
                    return S_OK;
                }
                const std::wstring payload = DecodeJsonString(json);
                const size_t colon = payload.find(L':');
                if (colon != std::wstring::npos && idx >= 0) {
                    tabs_[idx].scrollTop = _wtof(payload.substr(0, colon).c_str());
                    tabs_[idx].text = payload.substr(colon + 1);
                }
                next();
                return S_OK;
            });
        webview_->ExecuteScript(L"window.Moyue.getTabSnapshot()", handler.get());
    }
    void OpenTabFromState(int id) {
        const int idx = FindTabIndex(id);
        if (idx < 0) return;
        ActivateTab(id);
        if (dirty_ || path_.empty()) {
            markdown_ = tabs_[idx].text;
            tabs_[idx].text.clear(); tabs_[idx].text.shrink_to_fit();
            QueueDocument();
            return;
        }
        LoadedText loaded;
        if (LoadTextFile(path_, loaded) != LoadStatus::Ok) {
            // Never load an empty editable document when the backing file is unreadable:
            // saving it would wipe out whatever is (or returns) on disk.
            loadFailed_ = true; dirty_ = false; SyncActiveTab(); UpdateTitle();
            Notify(L"error", L"无法重新读取文件", L"已禁止保存，以免覆盖原文件。\n" + path_);
            markdown_.clear();
        } else {
            loadFailed_ = false;
            markdown_ = std::move(loaded.text);
            hadBom_ = loaded.bom; crlf_ = loaded.crlf;
            SyncActiveTab();
        }
        QueueDocument();
    }
    void SwitchToTab(int id, std::function<void()> onDone = {}) {
        const bool ownLock = !onDone;
        if (ownLock && openInFlight_) return;
        if (id == activeTabId_ || FindTabIndex(id) < 0) { if (onDone) onDone(); return; }
        if (ownLock) {
            openInFlight_ = true;
            auto release = [this]() { openInFlight_ = false; PumpOpenQueue(); };
            CaptureOutgoingAndRun([this, id, release]() { OpenTabFromState(id); release(); }, release);
            return;
        }
        CaptureOutgoingAndRun([this, id, onDone]() { OpenTabFromState(id); onDone(); }, onDone);
    }
    void CycleTab(int delta) {
        if (tabs_.size() < 2) return;
        const int idx = FindTabIndex(activeTabId_);
        const int next = (idx + delta + static_cast<int>(tabs_.size())) % static_cast<int>(tabs_.size());
        SwitchToTab(tabs_[next].id);
    }
    void RemoveTabNow(int id) {
        const int idx = FindTabIndex(id);
        if (idx < 0) return;
        const bool wasActive = (id == activeTabId_);
        tabs_.erase(tabs_.begin() + idx);
        if (tabs_.empty()) {
            tabs_.push_back(TabState{nextTabId_++, L"", L"", false, false, false, false, false, true, 0});
            ActivateTab(tabs_.front().id);
            QueueDocument();
            return;
        }
        if (wasActive) {
            const int nextIdx = (std::min)(idx, static_cast<int>(tabs_.size()) - 1);
            OpenTabFromState(tabs_[nextIdx].id);
        } else {
            PushTabs();
        }
    }
    void CloseTab(int id) {
        SyncActiveTab();
        const int idx = FindTabIndex(id);
        if (idx < 0) return;
        if (!tabs_[idx].dirty) { RemoveTabNow(id); return; }
        const std::wstring tabPath = tabs_[idx].path;
        PromptUnsaved(tabPath, [this, id](const std::wstring& action) {
            if (action == L"cancel") return;
            const int current = FindTabIndex(id);
            if (current < 0) return;
            if (action == L"discard") { RemoveTabNow(id); return; }
            if (id == activeTabId_) {
                closingTabId_ = id;
                afterSave_ = AfterSave::CloseTab;
                Save(false);
                return;
            }
            std::wstring target = tabs_[current].path;
            if (target.empty() && !PromptSavePath(target)) return;
            if (!WriteTextFile(target, tabs_[current].text, tabs_[current].hadBom, tabs_[current].crlf)) {
                Notify(L"error", L"保存失败", L"没能写入文件，请检查路径、权限和磁盘空间。");
                return;
            }
            RemoveTabNow(id);
        });
    }
    void SendDirListing(const std::wstring& dir, bool isRoot) {
        if (!webview_ || dir.empty()) {
            Execute(L"if(window.Moyue)window.Moyue.setDirListing({path:\"\",root:true,entries:[]});");
            return;
        }
        std::wstring clean = NormalizePath(dir);
        while (clean.size() > 3 && (clean.back() == L'\\' || clean.back() == L'/')) clean.pop_back();
        const std::wstring pattern = clean + (clean.back() == L'\\' ? L"*" : L"\\*");
        WIN32_FIND_DATAW data{};
        HANDLE find = FindFirstFileW(pattern.c_str(), &data);
        struct Entry { std::wstring name, path; bool isDir; };
        std::vector<Entry> entries;
        if (find != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring name = data.cFileName;
                if (name == L"." || name == L"..") continue;
                if (data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
                const bool isDir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                if (!isDir && !IsMarkdownPath(name)) continue;
                entries.push_back(Entry{name, clean + (clean.back() == L'\\' ? L"" : L"\\") + name, isDir});
            } while (FindNextFileW(find, &data) && entries.size() < 300);
            FindClose(find);
        }
        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
            if (a.isDir != b.isDir) return a.isDir;
            return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
        });
        std::wstring json = L"{\"path\":" + JsonString(clean) + L",\"root\":" + (isRoot ? L"true" : L"false") + L",\"entries\":[";
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i) json += L",";
            json += L"{\"name\":" + JsonString(entries[i].name) + L",\"path\":" + JsonString(entries[i].path) +
                    L",\"isDir\":" + (entries[i].isDir ? L"true" : L"false") + L"}";
        }
        json += L"]}";
        Execute(L"if(window.Moyue)window.Moyue.setDirListing(" + json + L");");
    }

    // ---- documents -----------------------------------------------------------
    void LoadPath(const std::wstring& rawPath, bool replaceActive, std::function<void()> onDone = {}) {
        const std::wstring path = NormalizePath(rawPath);
        auto loaded = std::make_shared<LoadedText>();
        switch (LoadTextFile(path, *loaded)) {
        case LoadStatus::Unreadable:
            Notify(L"error", L"打不开这个文件", L"没能读取文件内容，请检查文件是否仍存在或有读取权限。");
            if (onDone) onDone();
            return;
        case LoadStatus::BadEncoding:
            Notify(L"error", L"无法识别编码", L"为了避免损坏原文件，已取消打开。");
            if (onDone) onDone();
            return;
        case LoadStatus::Ok: break;
        }
        auto commit = [this, path, replaceActive, onDone, loaded](bool openReadOnly) {
            auto applyLoaded = [this, path, replaceActive, openReadOnly, onDone, loaded]() {
                SyncActiveTab();
                const bool reuseCurrent = replaceActive || (path_.empty() && !dirty_ && showWelcome_);
                if (!reuseCurrent) {
                    tabs_.push_back(TabState{nextTabId_++, L"", L"", false, false, false, false, false, false, 0});
                    activeTabId_ = tabs_.back().id;
                }
                path_ = path;
                markdown_ = std::move(loaded->text);
                hadBom_ = loaded->bom; crlf_ = loaded->crlf;
                dirty_ = false; readOnly_ = openReadOnly; loadFailed_ = false; showWelcome_ = false; scrollTop_ = 0;
                SyncActiveTab();
                RememberHistory(path_);
                UpdateTitle();
                MapDocumentFolder();
                QueueDocument();
                if (onDone) onDone();
            };
            if (replaceActive || (path_.empty() && !dirty_ && showWelcome_)) applyLoaded();
            else CaptureOutgoingAndRun(std::move(applyLoaded), onDone);
        };
        auto checkSize = [this, onDone, loaded, commit]() {
            if (loaded->text.size() <= 500000) { commit(false); return; }
            const double mb = static_cast<double>(loaded->text.size()) / 1000000.0;
            wchar_t title[128]{};
            swprintf_s(title, L"文件有点大（约 %.2f MB）", mb);
            ShowDialog(L"question", title, L"建议用只读预览打开，秒开且更省内存；也可以直接进入编辑。",
                       L"[{\"id\":\"cancel\",\"label\":\"取消\",\"style\":\"secondary\"},"
                       L"{\"id\":\"edit\",\"label\":\"进入编辑\",\"style\":\"secondary\"},"
                       L"{\"id\":\"readonly\",\"label\":\"只读预览（推荐）\",\"style\":\"primary\"}]",
                       [onDone, commit](const std::wstring& action) {
                           if (action == L"readonly") commit(true);
                           else if (action == L"edit") commit(false);
                           else if (onDone) onDone();
                       });
        };
        if (loaded->legacyEncoding) {
            ShowDialog(L"warning", L"检测到 GB18030 编码",
                       L"这个文件不是 UTF-8 编码，已按 GB18030 读取。\n保存时会转换为 UTF-8，要继续打开吗？",
                       L"[{\"id\":\"cancel\",\"label\":\"取消\",\"style\":\"secondary\"},"
                       L"{\"id\":\"ok\",\"label\":\"按 UTF-8 打开\",\"style\":\"primary\"}]",
                       [onDone, checkSize](const std::wstring& action) {
                           if (action == L"ok") checkSize();
                           else if (onDone) onDone();
                       });
            return;
        }
        checkSize();
    }

    void ResetDocument() {
        path_.clear(); markdown_.clear();
        hadBom_ = false; crlf_ = false; dirty_ = false; readOnly_ = false; loadFailed_ = false; showWelcome_ = false; scrollTop_ = 0;
        SyncActiveTab();
        UpdateTitle();
        QueueDocument();
    }

    void QueueDocument() {
        documentPending_ = true;
        // Do not execute JavaScript re-entrantly from a WebMessage callback.
        // Posting to the native queue also handles files opened before the
        // asynchronous WebView page has emitted its ready message.
        if (pageReady_) PostMessageW(hwnd_, kSendDocumentMessage, 0, 0);
    }
    void FlushDocument() {
        if (!pageReady_) return;
        if (documentPending_) {
            documentPending_ = false;
            SendDocument();
        }
        FlushDialogs();
    }
    void SendDocument() {
        if (!webview_) return;
        const std::wstring base = path_.empty() ? L"" : L"https://document.local/";
        Execute(L"if(window.Moyue)window.Moyue.setDocument({path:" + JsonString(path_) +
                L",base:" + JsonString(base) + L",markdown:" + JsonString(markdown_) +
                L",welcome:" + (showWelcome_ ? L"true" : L"false") +
                L",readOnly:" + (readOnly_ ? L"true" : L"false") +
                L",loadFailed:" + (loadFailed_ ? L"true" : L"false") +
                L",dirty:" + (dirty_ ? L"true" : L"false") +
                L",scrollTop:" + std::to_wstring(static_cast<int>(scrollTop_)) +
                L",theme:" + JsonString(theme_) +
                L",tabs:" + TabsJson() +
                L",activeTabId:" + std::to_wstring(activeTabId_) +
                L",history:" + HistoryJson() + L"});");
        // The editor now owns the text; do not keep a second copy resident.
        markdown_.clear(); markdown_.shrink_to_fit();
    }
    void MapDocumentFolder() {
        if (!webview_ || path_.empty()) return;
        if (auto webview3 = Query<ICoreWebView2_3>(webview_)) {
            const std::wstring folder = ParentDirectory(path_);
            webview3->SetVirtualHostNameToFolderMapping(L"document.local", folder.c_str(),
                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        }
    }
    void OpenDialog() {
        std::vector<wchar_t> path(32768, L'\0');
        OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = hwnd_;
        dialog.lpstrFilter = L"Markdown 文件 (*.md;*.markdown)\0*.md;*.markdown\0所有文件\0*.*\0";
        dialog.lpstrFile = path.data(); dialog.nMaxFile = static_cast<DWORD>(path.size());
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&dialog)) OpenPath(path.data());
    }
    void OpenDroppedFile(HDROP drop) {
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        std::vector<std::wstring> files;
        for (UINT index = 0; index < count; ++index) {
            const UINT length = DragQueryFileW(drop, index, nullptr, 0);
            std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1, L'\0');
            DragQueryFileW(drop, index, buffer.data(), length + 1);
            const std::wstring candidate(buffer.data());
            if (IsMarkdownPath(candidate)) files.push_back(candidate);
        }
        DragFinish(drop);
        if (files.empty()) {
            Notify(L"info", L"不支持的文件类型", L"请拖入 .md 或 .markdown 文件。");
            return;
        }
        for (const std::wstring& file : files) OpenPath(file);
    }
    bool OpenMarkdownUri(const std::wstring& uri) {
        // A relative link such as [next](other.md) resolves against the
        // virtual document host; map it back to the real folder.
        constexpr wchar_t documentHost[] = L"https://document.local/";
        std::wstring path;
        if (StartsWith(uri, documentHost)) {
            if (path_.empty()) return false;
            std::wstring relative = uri.substr(std::size(documentHost) - 1);
            relative = relative.substr(0, relative.find_first_of(L"?#"));
            path = ParentDirectory(path_) + L"\\" + DecodeFileUri(relative);
        } else {
            constexpr wchar_t prefix[] = L"file:///";
            if (!StartsWith(uri, prefix)) return false;
            path = DecodeFileUri(uri.substr(std::size(prefix) - 1));
        }
        std::replace(path.begin(), path.end(), L'/', L'\\');
        path = NormalizePath(path);
        if (!IsMarkdownPath(path)) return false;
        OpenPath(path);
        return true;
    }
    static std::wstring DecodeFileUri(const std::wstring& encoded) {
        std::wstring result;
        std::string utf8;
        auto flushUtf8 = [&]() {
            if (utf8.empty()) return;
            const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                static_cast<int>(utf8.size()), nullptr, 0);
            if (count > 0) {
                const size_t start = result.size();
                result.resize(start + static_cast<size_t>(count));
                MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                    result.data() + start, count);
            }
            utf8.clear();
        };
        auto hex = [](wchar_t value) -> int {
            if (value >= L'0' && value <= L'9') return value - L'0';
            if (value >= L'a' && value <= L'f') return value - L'a' + 10;
            if (value >= L'A' && value <= L'F') return value - L'A' + 10;
            return -1;
        };
        for (size_t i = 0; i < encoded.size(); ++i) {
            if (encoded[i] == L'%' && i + 2 < encoded.size()) {
                const int high = hex(encoded[i + 1]);
                const int low = hex(encoded[i + 2]);
                if (high >= 0 && low >= 0) {
                    utf8 += static_cast<char>(high * 16 + low);
                    i += 2;
                    continue;
                }
            }
            flushUtf8();
            result += encoded[i];
        }
        flushUtf8();
        return result;
    }

    bool PromptSavePath(std::wstring& outPath) {
        std::vector<wchar_t> target(32768, L'\0');
        if (!outPath.empty()) wcsncpy_s(target.data(), target.size(), outPath.c_str(), _TRUNCATE);
        OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = hwnd_;
        dialog.lpstrFilter = L"Markdown 文件 (*.md)\0*.md\0所有文件\0*.*\0";
        dialog.lpstrFile = target.data(); dialog.nMaxFile = static_cast<DWORD>(target.size());
        dialog.lpstrDefExt = L"md";
        dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&dialog)) return false;
        outPath = target.data();
        return true;
    }

    // Save is asynchronous: ask the editor for its text, then write it in
    // OnScript -> SaveCurrentText.  The target path only replaces path_ once
    // the write has succeeded.
    void Save(bool saveAs) {
        if (readOnly_ || loadFailed_) {
            afterSave_ = AfterSave::None;
            Notify(L"info", loadFailed_ ? L"已禁止保存" : L"当前为只读预览",
                   loadFailed_ ? L"文档无法读取或载入，为保护原文件已禁止保存。" : L"如需修改并保存，请先点击顶部的“切换为编辑模式”。");
            return;
        }
        savePath_ = path_;
        if ((saveAs || path_.empty()) && !PromptSavePath(savePath_)) {
            afterSave_ = AfterSave::None;
            return;
        }
        if (webview_) {
            auto handler = MakeCallback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>(
                [this](HRESULT hr, LPCWSTR json) { OnSaveScript(hr, json); return S_OK; });
            webview_->ExecuteScript(L"window.Moyue.getMarkdownForSave()", handler.get());
        }
    }
    void SaveCurrentText() {
        const std::wstring target = savePath_;
        if (target.empty() || !WriteTextFile(target, markdown_, hadBom_, crlf_)) {
            Notify(L"error", L"保存失败", L"没能写入文件，请检查路径、权限和磁盘空间。");
            afterSave_ = AfterSave::None;
            return;
        }
        markdown_.clear(); markdown_.shrink_to_fit();
        const bool pathChanged = target != path_;
        path_ = target; dirty_ = false;
        SyncActiveTab();
        if (pathChanged) MapDocumentFolder();
        RememberHistory(path_); UpdateTitle();
        // Save As changes the native path without reloading the editor: keep
        // the visible filename/history in sync and preserve selection/undo.
        Execute(L"window.Moyue.setFileMetadata({path:" + JsonString(path_) +
                L",base:\"https://document.local/\",history:" + HistoryJson() +
                L",tabs:" + TabsJson() + L",activeTabId:" + std::to_wstring(activeTabId_) +
                L"});window.Moyue.markSaved();");
        const AfterSave action = afterSave_;
        afterSave_ = AfterSave::None;
        const std::wstring next = pendingPath_;
        pendingPath_.clear();
        if (action == AfterSave::Close) BeginCloseAll();
        else if (action == AfterSave::CloseTab) { const int id = closingTabId_; closingTabId_ = -1; RemoveTabNow(id); }
        else if (action == AfterSave::OpenPath) LoadPath(next, true);
        else if (action == AfterSave::NewDocument) ResetDocument();
    }
    void UpdateTitle() {
        SetWindowTextW(hwnd_, ((dirty_ ? L"* " : L"") + (path_.empty() ? kAppName : FileName(path_) + L" — " + kAppName)).c_str());
        UpdateMenuState();
    }
    void ShowRuntimeError() { MessageBoxW(hwnd_, L"无法启动 WebView2。请确认 Microsoft Edge WebView2 Runtime 已安装。", kAppName, MB_ICONERROR); }

    HINSTANCE instance_{}; HWND hwnd_{}; HMODULE loader_{};
    ICoreWebView2Environment* environment_{}; ICoreWebView2Controller* controller_{}; ICoreWebView2* webview_{};
    // markdown_ only holds text in transit (load -> editor, editor -> disk).
    std::wstring path_, markdown_, savePath_, pendingPath_, pendingExportPath_, theme_ = L"light";
    std::vector<std::wstring> history_, openQueue_, queuedDialogs_;
    std::map<int, std::function<void(const std::wstring&)>> dialogCallbacks_;
    std::vector<TabState> tabs_;
    AfterSave afterSave_ = AfterSave::None;
    int activeTabId_ = 1, nextTabId_ = 2, closingTabId_ = -1, nextDialogId_ = 1;
    double scrollTop_ = 0;
    bool dirty_ = false, pageReady_ = false, documentPending_ = false, openInFlight_ = false, closingPromptActive_ = false;
    bool showWelcome_ = true, hadBom_ = false, crlf_ = false, readOnly_ = false, loadFailed_ = false;
};


} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WebViewApp app;
    if (!app.Create(instance, show)) return 1;
    int arguments = 0;
    LPWSTR* values = CommandLineToArgvW(GetCommandLineW(), &arguments);
    if (values && arguments > 1) app.OpenPath(values[1]);
    if (values) LocalFree(values);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0)) { TranslateMessage(&message); DispatchMessageW(&message); }
    CoUninitialize();
    return static_cast<int>(message.wParam);
}

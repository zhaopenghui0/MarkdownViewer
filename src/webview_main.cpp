#define UNICODE
#define _UNICODE

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <objbase.h>
#include <initguid.h>

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <string>
#include <vector>

#include "WebView2.h"
#include "code_formatter.h"
#include "resource.h"

namespace {

constexpr wchar_t kClassName[] = L"MoYueWebViewMarkdown";
constexpr wchar_t kAppName[] = L"墨阅 Markdown";
constexpr UINT kSendDocumentMessage = WM_APP + 1;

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

std::wstring ReadUtf8File(const std::wstring& path) {
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return {};
    std::string bytes((std::istreambuf_iterator<char>(file)), {});
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF)
        bytes.erase(0, 3);
    if (bytes.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                           bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()),
                        result.data(), length);
    return result;
}

bool WriteUtf8File(const std::wstring& path, const std::wstring& text) {
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length < 0) return false;
    std::string bytes(static_cast<size_t>(length), '\0');
    if (length)
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                            bytes.data(), length, nullptr, nullptr);
    std::ofstream file(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!file) return false;
    const unsigned char bom[] = {0xEF, 0xBB, 0xBF};
    file.write(reinterpret_cast<const char*>(bom), sizeof(bom));
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return file.good();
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

std::wstring FormatFencedBlocks(const std::wstring& markdown, bool& changed) {
    changed = false;
    std::wstring output;
    size_t cursor = 0;
    while (cursor < markdown.size()) {
        const size_t lineEnd = markdown.find(L'\n', cursor);
        const size_t end = lineEnd == std::wstring::npos ? markdown.size() : lineEnd;
        const std::wstring line = markdown.substr(cursor, end - cursor);
        const size_t marker = line.find_first_not_of(L" \t");
        const bool fenced = marker != std::wstring::npos &&
            (line.compare(marker, 3, L"```") == 0 || line.compare(marker, 3, L"~~~") == 0);
        if (!fenced) {
            output.append(markdown, cursor, (lineEnd == std::wstring::npos ? end : end + 1) - cursor);
            if (lineEnd == std::wstring::npos) break;
            cursor = end + 1;
            continue;
        }
        const std::wstring fence = line.substr(marker, 3);
        const std::wstring language = line.substr(marker + 3);
        const size_t bodyStart = lineEnd == std::wstring::npos ? end : end + 1;
        size_t close = bodyStart;
        while (close < markdown.size()) {
            const size_t closeEnd = markdown.find(L'\n', close);
            const size_t actualEnd = closeEnd == std::wstring::npos ? markdown.size() : closeEnd;
            const std::wstring closeLine = markdown.substr(close, actualEnd - close);
            if (closeLine.find(fence) == 0) break;
            if (closeEnd == std::wstring::npos) { close = markdown.size(); break; }
            close = closeEnd + 1;
        }
        if (close >= markdown.size()) { output.append(markdown, cursor, markdown.size() - cursor); break; }
        const std::wstring body = markdown.substr(bodyStart, close - bodyStart);
        std::wstring formatted, message;
        output.append(markdown, cursor, bodyStart - cursor);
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

template <typename Interface> const IID& InterfaceId();
template <> const IID& InterfaceId<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>() {
    return IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
}
template <> const IID& InterfaceId<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>() {
    return IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler;
}
template <> const IID& InterfaceId<ICoreWebView2WebMessageReceivedEventHandler>() {
    return IID_ICoreWebView2WebMessageReceivedEventHandler;
}
template <> const IID& InterfaceId<ICoreWebView2NavigationStartingEventHandler>() {
    return IID_ICoreWebView2NavigationStartingEventHandler;
}
template <> const IID& InterfaceId<ICoreWebView2NewWindowRequestedEventHandler>() {
    return IID_ICoreWebView2NewWindowRequestedEventHandler;
}
template <> const IID& InterfaceId<ICoreWebView2ExecuteScriptCompletedHandler>() {
    return IID_ICoreWebView2ExecuteScriptCompletedHandler;
}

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

class EnvironmentHandler final : public ComCallbackBase<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> {
public:
    explicit EnvironmentHandler(WebViewApp* app) : app_(app) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Environment* environment) override;
private: WebViewApp* app_;
};
class ControllerHandler final : public ComCallbackBase<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> {
public:
    explicit ControllerHandler(WebViewApp* app) : app_(app) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Controller* controller) override;
private: WebViewApp* app_;
};
class MessageHandler final : public ComCallbackBase<ICoreWebView2WebMessageReceivedEventHandler> {
public:
    explicit MessageHandler(WebViewApp* app) : app_(app) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override;
private: WebViewApp* app_;
};
class NavigationHandler final : public ComCallbackBase<ICoreWebView2NavigationStartingEventHandler> {
public:
    explicit NavigationHandler(WebViewApp* app) : app_(app) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) override;
private: WebViewApp* app_;
};
class NewWindowHandler final : public ComCallbackBase<ICoreWebView2NewWindowRequestedEventHandler> {
public:
    explicit NewWindowHandler(WebViewApp* app) : app_(app) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) override;
private: WebViewApp* app_;
};
class ScriptHandler final : public ComCallbackBase<ICoreWebView2ExecuteScriptCompletedHandler> {
public:
    ScriptHandler(WebViewApp* app, bool saveAfter) : app_(app), saveAfter_(saveAfter) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, LPCWSTR json) override;
private: WebViewApp* app_; bool saveAfter_;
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
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = WindowProc;
        windowClass.hInstance = instance;
        windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(ID_APP_ICON));
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = kClassName;
        RegisterClassW(&windowClass);
        hwnd_ = CreateWindowExW(0, kClassName, kAppName, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1320, 860, nullptr,
                                BuildMenu(), instance, this);
        if (!hwnd_) return false;
        // WebView2 is hosted inside this window, but Explorer still delivers
        // an HDROP to the top-level owner when it is explicitly registered.
        DragAcceptFiles(hwnd_, TRUE);
        ShowWindow(hwnd_, show);
        UpdateWindow(hwnd_);
        StartWebView();
        return true;
    }

    void OpenPath(const std::wstring& path) {
        const std::wstring text = ReadUtf8File(path);
        if (text.empty()) {
            std::ifstream check(path.c_str(), std::ios::binary);
            if (!check) { MessageBoxW(hwnd_, L"无法读取 Markdown 文件。", kAppName, MB_ICONERROR); return; }
        }
        path_ = path;
        markdown_ = text;
        savedMarkdown_ = text;
        dirty_ = false;
        RememberHistory(path_);
        UpdateTitle();
        MapDocumentFolder();
        QueueDocument();
    }

    void OnEnvironment(HRESULT result, ICoreWebView2Environment* environment) {
        if (FAILED(result) || !environment) { ShowRuntimeError(); return; }
        environment_ = environment; environment_->AddRef();
        environment_->CreateCoreWebView2Controller(hwnd_, new ControllerHandler(this));
    }

    void OnController(HRESULT result, ICoreWebView2Controller* controller) {
        if (FAILED(result) || !controller) { ShowRuntimeError(); return; }
        controller_ = controller; controller_->AddRef();
        controller_->get_CoreWebView2(&webview_);
        RECT bounds{}; GetClientRect(hwnd_, &bounds); controller_->put_Bounds(bounds);
        ICoreWebView2Settings* settings = nullptr;
        if (SUCCEEDED(webview_->get_Settings(&settings)) && settings) {
            settings->put_IsStatusBarEnabled(FALSE);
            settings->put_AreDefaultContextMenusEnabled(TRUE);
            settings->Release();
        }
        EventRegistrationToken token{};
        webview_->add_WebMessageReceived(new MessageHandler(this), &token);
        webview_->add_NavigationStarting(new NavigationHandler(this), &token);
        webview_->add_NewWindowRequested(new NewWindowHandler(this), &token);
        ICoreWebView2_3* webview3 = nullptr;
        if (SUCCEEDED(webview_->QueryInterface(IID_ICoreWebView2_3,
                                               reinterpret_cast<void**>(&webview3))) && webview3) {
            const std::wstring assets = ModuleDirectory() + L"\\web";
            webview3->SetVirtualHostNameToFolderMapping(L"moyue.local", assets.c_str(),
                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
            webview3->SetVirtualHostNameToFolderMapping(L"document.local", ModuleDirectory().c_str(),
                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
            webview3->Release();
        }
        // Command-line documents are loaded before the asynchronous WebView
        // controller exists; map their folder now so relative images work on
        // the first render as well as after File > Open.
        if (!path_.empty()) MapDocumentFolder();
        // Keep the local editor shell cache-safe across in-place updates.
        // WebView2 otherwise may reuse a previously cached index.html even
        // though the executable's adjacent web assets have been replaced.
        // A fixed version string still reuses cached HTML on later builds.
        // Give each editor launch a fresh shell URL, including across processes.
        FILETIME launchTime{};
        GetSystemTimeAsFileTime(&launchTime);
        ULARGE_INTEGER launchStamp{};
        launchStamp.LowPart = launchTime.dwLowDateTime;
        launchStamp.HighPart = launchTime.dwHighDateTime;
        const std::wstring shellUrl = L"https://moyue.local/index.html?v=" +
            std::to_wstring(launchStamp.QuadPart);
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
        constexpr wchar_t changed[] = L"changed:";
        constexpr wchar_t format[] = L"format-code:";
        constexpr wchar_t command[] = L"command:";
        constexpr wchar_t history[] = L"open-history:";
        if (message.rfind(changed, 0) == 0) {
            markdown_ = message.substr(std::size(changed) - 1);
            dirty_ = markdown_ != savedMarkdown_;
            UpdateTitle();
        } else if (message.rfind(format, 0) == 0) {
            markdown_ = message.substr(std::size(format) - 1);
            bool changedCode = false;
            const std::wstring formatted = FormatFencedBlocks(markdown_, changedCode);
            if (changedCode) {
                markdown_ = formatted; dirty_ = markdown_ != savedMarkdown_;
                Execute(L"window.Moyue.setMarkdown(" + JsonString(markdown_) + L");");
                UpdateTitle();
            }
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
        }
    }

    void OnScript(HRESULT result, LPCWSTR json, bool saveAfter) {
        if (FAILED(result) || !json) return;
        markdown_ = DecodeJsonString(json);
        dirty_ = markdown_ != savedMarkdown_;
        if (saveAfter) SaveCurrentText();
    }

    void OnNavigation(ICoreWebView2NavigationStartingEventArgs* args) {
        LPWSTR raw = nullptr;
        if (SUCCEEDED(args->get_Uri(&raw)) && raw) {
            const bool opened = OpenMarkdownUri(raw);
            CoTaskMemFree(raw);
            if (opened) args->put_Cancel(TRUE);
        }
    }

    void OnNewWindow(ICoreWebView2NewWindowRequestedEventArgs* args) {
        LPWSTR raw = nullptr;
        if (SUCCEEDED(args->get_Uri(&raw)) && raw) {
            const bool opened = OpenMarkdownUri(raw);
            CoTaskMemFree(raw);
            if (opened) args->put_Handled(TRUE);
        }
    }

    void Resize() {
        if (!controller_) return;
        RECT bounds{}; GetClientRect(hwnd_, &bounds); controller_->put_Bounds(bounds);
    }

    void Command(WORD command) {
        switch (command) {
        case IDM_OPEN: OpenDialog(); break;
        case IDM_SAVE: Save(false); break;
        case IDM_SAVE_AS: Save(true); break;
        case IDM_EXIT: SendMessageW(hwnd_, WM_CLOSE, 0, 0); break;
        case IDM_UNDO: Execute(L"window.Moyue.undo();"); break;
        case IDM_REDO: Execute(L"window.Moyue.redo();"); break;
        case IDM_CUT: Execute(L"document.execCommand('cut');"); break;
        case IDM_COPY: Execute(L"document.execCommand('copy');"); break;
        case IDM_PASTE: Execute(L"document.execCommand('paste');"); break;
        case IDM_SELECT_ALL: Execute(L"document.execCommand('selectAll');"); break;
        case IDM_FORMAT_CODE: Execute(L"chrome.webview.postMessage('format-code:'+window.Moyue.getMarkdown());"); break;
        case IDM_TOGGLE_OUTLINE: Execute(L"document.getElementById('sidebar').classList.toggle('collapsed');"); break;
        case IDM_RELOAD: if (!path_.empty()) OpenPath(path_); break;
        case IDM_ABOUT: MessageBoxW(hwnd_, L"墨阅 Markdown\nWebView2 WYSIWYG Markdown 编辑器", kAppName, MB_OK | MB_ICONINFORMATION); break;
        }
    }

    bool RequestClose() {
        if (!dirty_) return true;
        const int choice = MessageBoxW(hwnd_, L"Markdown 有未保存修改，是否保存？", kAppName,
                                       MB_YESNOCANCEL | MB_ICONQUESTION);
        if (choice == IDCANCEL) return false;
        if (choice == IDYES) { closeAfterSave_ = true; Save(false); return false; }
        return true;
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
        case WM_CLOSE: if (app->RequestClose()) DestroyWindow(hwnd); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: return DefWindowProcW(hwnd, message, wParam, lParam);
        }
    }

    HMENU BuildMenu() {
        HMENU menu = CreateMenu();
        HMENU file = CreatePopupMenu();
        AppendMenuW(file, MF_STRING, IDM_OPEN, L"打开(&O)\tCtrl+O");
        AppendMenuW(file, MF_STRING, IDM_SAVE, L"保存(&S)\tCtrl+S");
        AppendMenuW(file, MF_STRING, IDM_SAVE_AS, L"另存为(&A)");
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
        AppendMenuW(edit, MF_STRING, IDM_FORMAT_CODE, L"格式化代码块\tCtrl+Alt+L");
        HMENU view = CreatePopupMenu();
        AppendMenuW(view, MF_STRING, IDM_TOGGLE_OUTLINE, L"显示/隐藏大纲");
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
        const std::wstring dataFolder = ModuleDirectory() + L"\\WebView2Data";
        if (FAILED(create(nullptr, dataFolder.c_str(), nullptr, new EnvironmentHandler(this)))) ShowRuntimeError();
    }

    void Execute(const std::wstring& script) { if (webview_) webview_->ExecuteScript(script.c_str(), nullptr); }
    std::wstring HistoryPath() const { return ModuleDirectory() + L"\\history.txt"; }
    void LoadHistory() {
        history_.clear();
        const std::wstring saved = ReadUtf8File(HistoryPath());
        size_t start = 0;
        while (start < saved.size()) {
            const size_t end = saved.find_first_of(L"\r\n", start);
            const std::wstring entry = saved.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
            if (!entry.empty() && std::find(history_.begin(), history_.end(), entry) == history_.end())
                history_.push_back(entry);
            if (history_.size() == 15 || end == std::wstring::npos) break;
            start = saved.find_first_not_of(L"\r\n", end);
            if (start == std::wstring::npos) break;
        }
    }
    void SaveHistory() const {
        std::wstring saved;
        for (const std::wstring& entry : history_) {
            if (!saved.empty()) saved += L"\n";
            saved += entry;
        }
        WriteUtf8File(HistoryPath(), saved);
    }
    void RememberHistory(const std::wstring& path) {
        if (path.empty()) return;
        history_.erase(std::remove(history_.begin(), history_.end(), path), history_.end());
        history_.insert(history_.begin(), path);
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
    void QueueDocument() {
        documentPending_ = true;
        // Do not execute JavaScript re-entrantly from a WebMessage callback.
        // Posting to the native queue also handles files opened before the
        // asynchronous WebView page has emitted its ready message.
        if (pageReady_) PostMessageW(hwnd_, kSendDocumentMessage, 0, 0);
    }
    void FlushDocument() {
        if (!pageReady_ || !documentPending_) return;
        documentPending_ = false;
        SendDocument();
    }
    void SendDocument() {
        if (!webview_) return;
        const std::wstring base = path_.empty() ? L"" : L"https://document.local/";
        Execute(L"if(window.Moyue)window.Moyue.setDocument({path:" + JsonString(path_) +
                L",base:" + JsonString(base) + L",markdown:" + JsonString(markdown_) +
                L",history:" + HistoryJson() + L"});");
    }
    void MapDocumentFolder() {
        if (!webview_ || path_.empty()) return;
        ICoreWebView2_3* webview3 = nullptr;
        if (SUCCEEDED(webview_->QueryInterface(IID_ICoreWebView2_3, reinterpret_cast<void**>(&webview3))) && webview3) {
            const std::wstring folder = ParentDirectory(path_);
            webview3->SetVirtualHostNameToFolderMapping(L"document.local", folder.c_str(),
                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
            webview3->Release();
        }
    }
    void OpenDialog() {
        wchar_t path[MAX_PATH]{};
        OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = hwnd_;
        dialog.lpstrFilter = L"Markdown 文件 (*.md;*.markdown)\0*.md;*.markdown\0所有文件\0*.*\0";
        dialog.lpstrFile = path; dialog.nMaxFile = MAX_PATH; dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&dialog)) OpenPath(path);
    }
    void OpenDroppedFile(HDROP drop) {
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        if (count != 1) { DragFinish(drop); return; }
        const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
        std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1, L'\0');
        DragQueryFileW(drop, 0, buffer.data(), length + 1);
        const std::wstring path(buffer.data());
        DragFinish(drop);
        const size_t extension = path.find_last_of(L'.');
        std::wstring suffix = extension == std::wstring::npos ? L"" : path.substr(extension);
        std::transform(suffix.begin(), suffix.end(), suffix.begin(), towlower);
        if (suffix != L".md" && suffix != L".markdown") {
            MessageBoxW(hwnd_, L"请拖入 .md 或 .markdown 文件。", kAppName, MB_ICONINFORMATION);
            return;
        }
        OpenPath(path);
    }
    bool OpenMarkdownUri(const std::wstring& uri) {
        constexpr wchar_t prefix[] = L"file:///";
        if (uri.rfind(prefix, 0) != 0) return false;
        std::wstring path = DecodeFileUri(uri.substr(std::size(prefix) - 1));
        std::replace(path.begin(), path.end(), L'/', L'\\');
        const size_t extension = path.find_last_of(L'.');
        std::wstring suffix = extension == std::wstring::npos ? L"" : path.substr(extension);
        std::transform(suffix.begin(), suffix.end(), suffix.begin(), towlower);
        if (suffix != L".md" && suffix != L".markdown") return false;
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
    void Save(bool saveAs) {
        if (saveAs || path_.empty()) {
            wchar_t target[MAX_PATH]{};
            if (!path_.empty()) wcsncpy_s(target, path_.c_str(), _TRUNCATE);
            OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = hwnd_;
            dialog.lpstrFilter = L"Markdown 文件 (*.md)\0*.md\0所有文件\0*.*\0";
            dialog.lpstrFile = target; dialog.nMaxFile = MAX_PATH; dialog.lpstrDefExt = L"md";
            dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
            if (!GetSaveFileNameW(&dialog)) { closeAfterSave_ = false; return; }
            path_ = target; MapDocumentFolder(); UpdateTitle();
        }
        if (webview_) webview_->ExecuteScript(L"window.Moyue.getMarkdown()", new ScriptHandler(this, true));
    }
    void SaveCurrentText() {
        if (path_.empty()) return;
        if (!WriteUtf8File(path_, markdown_)) { MessageBoxW(hwnd_, L"无法保存文件。", kAppName, MB_ICONERROR); closeAfterSave_ = false; return; }
        savedMarkdown_ = markdown_; dirty_ = false; RememberHistory(path_); UpdateTitle();
        // Save As changes the native path without reloading the editor: keep
        // the visible filename/history in sync and preserve selection/undo.
        Execute(L"window.Moyue.setFileMetadata({path:" + JsonString(path_) +
                L",base:\"https://document.local/\",history:" + HistoryJson() + L"});window.Moyue.markSaved();");
        if (closeAfterSave_) { closeAfterSave_ = false; DestroyWindow(hwnd_); }
    }
    void UpdateTitle() { SetWindowTextW(hwnd_, ((dirty_ ? L"* " : L"") + (path_.empty() ? kAppName : FileName(path_) + L" — " + kAppName)).c_str()); }
    void ShowRuntimeError() { MessageBoxW(hwnd_, L"无法启动 WebView2。请确认 Microsoft Edge WebView2 Runtime 已安装。", kAppName, MB_ICONERROR); }

    HINSTANCE instance_{}; HWND hwnd_{}; HMODULE loader_{};
    ICoreWebView2Environment* environment_{}; ICoreWebView2Controller* controller_{}; ICoreWebView2* webview_{};
    std::wstring path_, markdown_, savedMarkdown_;
    std::vector<std::wstring> history_;
    bool dirty_ = false, closeAfterSave_ = false, pageReady_ = false, documentPending_ = false;
};

HRESULT EnvironmentHandler::Invoke(HRESULT result, ICoreWebView2Environment* environment) { app_->OnEnvironment(result, environment); return S_OK; }
HRESULT ControllerHandler::Invoke(HRESULT result, ICoreWebView2Controller* controller) { app_->OnController(result, controller); return S_OK; }
HRESULT MessageHandler::Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) { app_->OnMessage(args); return S_OK; }
HRESULT NavigationHandler::Invoke(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) { app_->OnNavigation(args); return S_OK; }
HRESULT NewWindowHandler::Invoke(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) { app_->OnNewWindow(args); return S_OK; }
HRESULT ScriptHandler::Invoke(HRESULT result, LPCWSTR json) { app_->OnScript(result, json, saveAfter_); return S_OK; }

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int show) {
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

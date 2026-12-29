// The guest embedder's Windows half (guest_embedder_platform.hpp): a
// top-level window as the parent, PeekMessage turns, LoadLibrary modules.

#include "guest_embedder_platform.hpp"

#include <windows.h>
#include <objbase.h>
#include <tlhelp32.h>

#include <clocale>
#include <cstdlib>
#include <cwchar>
#include <string>

namespace guest_embedder {
namespace {

HWND parent_window = nullptr;
HWND spare_window = nullptr;
bool com_started = false;

LRESULT CALLBACK parent_procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    return DefWindowProcW(window, message, wparam, lparam);
}

std::wstring widen(const std::string& text) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length > 0 ? length : 1), L'\0');
    if (length > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), length);
    }
    wide.resize(wcslen(wide.c_str()));
    return wide;
}

// The thread's DPI awareness context as its awareness value (the process
// default unless a thread context was left set), and the process's.
std::string dpi_text() {
    using GetThreadContext = decltype(&::GetThreadDpiAwarenessContext);
    using GetAwareness = decltype(&::GetAwarenessFromDpiAwarenessContext);
    using GetProcessContext = decltype(&::GetDpiAwarenessContextForProcess);
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 == nullptr) {
        return "dpi ?";
    }
    const GetThreadContext thread_context =
        reinterpret_cast<GetThreadContext>(GetProcAddress(user32, "GetThreadDpiAwarenessContext"));
    const GetAwareness awareness =
        reinterpret_cast<GetAwareness>(GetProcAddress(user32, "GetAwarenessFromDpiAwarenessContext"));
    const GetProcessContext process_context =
        reinterpret_cast<GetProcessContext>(GetProcAddress(user32, "GetDpiAwarenessContextForProcess"));
    std::string text = "dpi";
    if (thread_context != nullptr && awareness != nullptr) {
        text += " thread=" + std::to_string(static_cast<int>(awareness(thread_context())));
    }
    if (process_context != nullptr && awareness != nullptr) {
        text += " process=" + std::to_string(static_cast<int>(awareness(process_context(GetCurrentProcess()))));
    }
    return text;
}

std::string apartment_text() {
    APTTYPE type{};
    APTTYPEQUALIFIER qualifier{};
    const HRESULT read = CoGetApartmentType(&type, &qualifier);
    if (FAILED(read)) {
        return "com none";
    }
    return "com " + std::to_string(static_cast<int>(type)) + "/" + std::to_string(static_cast<int>(qualifier));
}

std::string environment_text() {
    LPWCH const block = GetEnvironmentStringsW();
    std::size_t entries = 0U;
    std::size_t characters = 0U;
    if (block != nullptr) {
        const wchar_t* cursor = block;
        while (*cursor != L'\0') {
            const std::size_t length = wcslen(cursor);
            entries = entries + 1U;
            characters = characters + length;
            cursor = cursor + length + 1U;
        }
        FreeEnvironmentStringsW(block);
    }
    return "environment " + std::to_string(entries) + "/" + std::to_string(characters);
}

} // namespace

bool start() {
    // The embedder's own apartment, as a plug-in host's UI thread has one;
    // the guest must find it and leave it.
    com_started = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    WNDCLASSEXW native_class{};
    native_class.cbSize = sizeof(native_class);
    native_class.lpfnWndProc = parent_procedure;
    native_class.hInstance = GetModuleHandleW(nullptr);
    native_class.lpszClassName = L"GUIFormsGuestEmbedderParent";
    if (RegisterClassExW(&native_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    parent_window = CreateWindowExW(0, native_class.lpszClassName, L"guest embedder", WS_OVERLAPPEDWINDOW |
                                    WS_CLIPCHILDREN, 40, 40, 400, 300, nullptr, nullptr, native_class.hInstance,
                                    nullptr);
    if (parent_window == nullptr) {
        return false;
    }
    ShowWindow(parent_window, SW_SHOWNOACTIVATE);
    return true;
}

void stop() {
    if (parent_window != nullptr) {
        DestroyWindow(parent_window);
        parent_window = nullptr;
    }
    turn();
    if (com_started) {
        CoUninitialize();
    }
}

GuestTestParent parent() {
    GuestTestParent result{};
    result.platform = guest_test_windows;
    result.native = parent_window;
    return result;
}

GuestTestParent make_spare_parent() {
    spare_window = CreateWindowExW(0, L"GUIFormsGuestEmbedderParent", L"guest embedder spare",
                                   WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 60, 60, 400, 300, nullptr, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    GuestTestParent result{};
    result.platform = guest_test_windows;
    result.native = spare_window;
    return result;
}

void destroy_spare_parent() {
    if (spare_window != nullptr) {
        DestroyWindow(spare_window);
        spare_window = nullptr;
    }
}

const GuestTestLoop* loop() {
    return nullptr;
}

void turn() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

int child_count() {
    int count = 0;
    HWND child = GetWindow(parent_window, GW_CHILD);
    while (child != nullptr) {
        count = count + 1;
        child = GetWindow(child, GW_HWNDNEXT);
    }
    return count;
}

bool child_shown() {
    const HWND child = GetWindow(parent_window, GW_CHILD);
    const bool shown = child != nullptr && IsWindowVisible(child) != FALSE;
    return shown;
}

Citizenship citizenship() {
    Citizenship result{};
    // std-rules: allow(locale-change) reads the locale, to show that a guest leaves its host's unchanged
    const char* const locale = std::setlocale(LC_ALL, nullptr);
    result.text = dpi_text() + "; " + apartment_text() + "; locale " + std::string(locale != nullptr ? locale : "?") +
                  "; " + environment_text();
    return result;
}

void* load(const std::string& path) {
    const HMODULE module = LoadLibraryW(widen(path).c_str());
    return module;
}

void* symbol(void* const module, const char* const name) {
    void* const found = reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), name));
    return found;
}

bool unload(void* const module, const std::string& path) {
    FreeLibrary(static_cast<HMODULE>(module));
    const bool gone = GetModuleHandleW(widen(path).c_str()) == nullptr;
    return gone;
}

std::string foreign_class(void* const module) {
    static_cast<void>(module);
    return {};
}

std::string after_last_guest(void* const module) {
    // The guest class's name (windows_guest.inc): the prefix and the module's
    // address in hexadecimal.
    wchar_t name[64]{};
    swprintf(name, 64, L"GUIForms.Guest.v1.%0*llx", static_cast<int>(2U * sizeof(std::uintptr_t)),
             static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(module)));
    WNDCLASSEXW found{};
    found.cbSize = sizeof(found);
    if (GetClassInfoExW(static_cast<HINSTANCE>(module), name, &found) != FALSE) {
        return "its guest window class is still registered";
    }
    return {};
}

std::uint64_t mapping_count() {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0U;
    }
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    std::uint64_t count = 0U;
    for (BOOL more = Module32FirstW(snapshot, &entry); more != FALSE; more = Module32NextW(snapshot, &entry)) {
        count = count + 1U;
    }
    CloseHandle(snapshot);
    return count;
}

std::uint64_t thread_count() {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0U;
    }
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    std::uint64_t count = 0U;
    const DWORD process = GetCurrentProcessId();
    for (BOOL more = Thread32First(snapshot, &entry); more != FALSE; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID == process) {
            count = count + 1U;
        }
    }
    CloseHandle(snapshot);
    return count;
}

std::uint64_t native_count() {
    const HANDLE process = GetCurrentProcess();
    return static_cast<std::uint64_t>(GetGuiResources(process, GR_USEROBJECTS)) +
           static_cast<std::uint64_t>(GetGuiResources(process, GR_GDIOBJECTS));
}

} // namespace guest_embedder

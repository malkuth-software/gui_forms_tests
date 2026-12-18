// GUI.Forms windows show the program's own icon (windows_program_icon.hpp):
// a window class filled by fill_program_class_icons names the executable's
// icon group 1 at the system's icon sizes, never Windows' generic icon when
// the group exists; a window takes the group again at a monitor's DPI
// (ProgramWindowIcons); and a module without the group falls back to the
// generic icon. This executable carries group 1 (program_icon.rc), as
// gui_forms_application_identity gives every program.
#include "src/surface/windows/application/windows_program_icon.hpp"

#include <cstdlib>
#include <iostream>

namespace {

namespace windows_detail = gui_forms::host::windows_detail;

// Windows' generic application icon, named in its wide form: this program
// is compiled without UNICODE, so the header is proved to compile under
// either character set, and IDI_APPLICATION here would be narrow.
HICON generic_icon() {
    const HICON icon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512)); // IDI_APPLICATION
    return icon;
}

// The width of an icon's colour bitmap, or 0.
int icon_width(HICON icon) {
    ICONINFO info{};
    if (icon == nullptr || !GetIconInfo(icon, &info)) {
        return 0;
    }
    BITMAP bitmap{};
    const HBITMAP shown = info.hbmColor != nullptr ? info.hbmColor : info.hbmMask;
    const int read = GetObjectW(shown, sizeof(bitmap), &bitmap);
    if (info.hbmColor != nullptr) {
        DeleteObject(info.hbmColor);
    }
    if (info.hbmMask != nullptr) {
        DeleteObject(info.hbmMask);
    }
    const int width = read != 0 ? bitmap.bmWidth : 0;
    return width;
}

bool check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "windows_program_icon: " << what << '\n';
    }
    return condition;
}

bool class_icon_is_the_programs() {
    const HINSTANCE module = GetModuleHandleW(nullptr);
    const HICON generic = generic_icon();
    bool passed = check(windows_detail::program_has_icon_group(module), "the test executable has no icon group 1");
    WNDCLASSEXW native_class{};
    native_class.cbSize = sizeof(native_class);
    native_class.lpfnWndProc = DefWindowProcW;
    native_class.hInstance = module;
    native_class.lpszClassName = L"GUI.Forms.ProgramIconTest";
    windows_detail::fill_program_class_icons(native_class, module);
    passed = check(native_class.hIcon != nullptr && native_class.hIcon != generic,
                   "the class names Windows' generic icon though the executable has its own") && passed;
    passed = check(native_class.hIconSm != nullptr, "the class has no small icon") && passed;
    passed = check(icon_width(native_class.hIcon) == GetSystemMetrics(SM_CXICON),
                   "the class icon is not at the system's large icon size") && passed;
    passed = check(icon_width(native_class.hIconSm) == GetSystemMetrics(SM_CXSMICON),
                   "the class's small icon is not at the system's small icon size") && passed;
    const ATOM registered = RegisterClassExW(&native_class);
    if (!check(registered != 0, "RegisterClassExW failed")) {
        return false;
    }
    const HWND window = CreateWindowExW(0, native_class.lpszClassName, L"Program icon", WS_OVERLAPPEDWINDOW, 0, 0,
                                        200, 120, nullptr, nullptr, module, nullptr);
    if (!check(window != nullptr, "CreateWindowExW failed")) {
        UnregisterClassW(native_class.lpszClassName, module);
        return false;
    }
    const HICON class_icon = reinterpret_cast<HICON>(GetClassLongPtrW(window, GCLP_HICON));
    passed = check(class_icon == native_class.hIcon, "the window's class icon is not the program's") && passed;
    // At twice the system DPI the window shows group 1 at that DPI's sizes.
    {
        windows_detail::ProgramWindowIcons icons{};
        const UINT dpi = 192U;
        passed = check(icons.apply(window, dpi), "the program's icon does not apply at 192 DPI") && passed;
        const HICON shown = reinterpret_cast<HICON>(SendMessageW(window, WM_GETICON, ICON_BIG, 0));
        passed = check(shown != nullptr && shown != generic, "the window shows no program icon") && passed;
        passed = check(icon_width(shown) == windows_detail::icon_side_for_dpi(SM_CXICON, dpi),
                       "the window's icon is not at its DPI's size") && passed;
        SendMessageW(window, WM_SETICON, ICON_BIG, 0);
        SendMessageW(window, WM_SETICON, ICON_SMALL, 0);
        icons.release();
    }
    DestroyWindow(window);
    UnregisterClassW(native_class.lpszClassName, module);
    return passed;
}

bool module_without_group_keeps_the_generic_icon() {
    // ntdll.dll carries version information and no icon group.
    const HINSTANCE module = GetModuleHandleW(L"ntdll.dll");
    if (module == nullptr || windows_detail::program_has_icon_group(module)) {
        std::cerr << "windows_program_icon: ntdll.dll is not an icon-free module here; the fallback is not checked\n";
        return true;
    }
    WNDCLASSEXW native_class{};
    windows_detail::fill_program_class_icons(native_class, module);
    const bool passed = check(native_class.hIcon == generic_icon() &&
                                  native_class.hIconSm == nullptr,
                              "a module without icon group 1 does not fall back to the generic icon");
    return passed;
}

} // namespace

int main() {
    const bool program = class_icon_is_the_programs();
    const bool fallback = module_without_group_keeps_the_generic_icon();
    if (!program || !fallback) {
        return EXIT_FAILURE;
    }
    std::cout << "windows_program_icon: the class and window icons are the program's\n";
    return EXIT_SUCCESS;
}

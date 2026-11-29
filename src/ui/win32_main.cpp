#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <string>

namespace {
constexpr wchar_t kClassName[] = L"BlueEndMainWindow";
enum : UINT { ID_EXIT = 100, ID_ABOUT = 101 };

HMENU AddMenu(HMENU root, const wchar_t* title) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(menu), title);
    return menu;
}
void AddUnavailable(HMENU menu, const wchar_t* label) {
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, label);
}
HMENU BuildMenus() {
    HMENU root = CreateMenu();
    HMENU file = AddMenu(root, L"File");
    AppendMenuW(file, MF_STRING | MF_GRAYED, 0, L"Load game...");
    AppendMenuW(file, MF_STRING | MF_GRAYED, 0, L"Load game folder...");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_EXIT, L"Exit");

    const wchar_t* groups[] = {L"Emulation", L"Options", L"CPU", L"Graphics",
        L"Audio", L"Input", L"GamePad", L"System", L"Tools", L"Debug"};
    for (const auto* name : groups) {
        HMENU menu = AddMenu(root, name);
        if (wcscmp(name, L"Emulation") == 0) {
            AddUnavailable(menu, L"Start"); AddUnavailable(menu, L"Pause");
            AddUnavailable(menu, L"Stop"); AddUnavailable(menu, L"Save state");
            AddUnavailable(menu, L"Load state");
        } else if (wcscmp(name, L"Options") == 0) {
            AddUnavailable(menu, L"General settings...");
            AddUnavailable(menu, L"Game paths...");
        } else if (wcscmp(name, L"Graphics") == 0) {
            AddUnavailable(menu, L"Graphics settings...");
            AddUnavailable(menu, L"Shader cache");
        } else if (wcscmp(name, L"Input") == 0 || wcscmp(name, L"GamePad") == 0) {
            AddUnavailable(menu, L"Configure controller...");
        } else AddUnavailable(menu, L"Not implemented yet");
    }
    HMENU help = AddMenu(root, L"Help");
    AppendMenuW(help, MF_STRING, ID_ABOUT, L"About BlueEnd");
    return root;
}
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_EXIT: DestroyWindow(hwnd); return 0;
        case ID_ABOUT:
            MessageBoxW(hwnd,
                L"BlueEnd 0.0.3b\nIndependent Nintendo Wii U emulator project.\n"
                L"Emulation features are not available in this build.",
                L"About BlueEnd", MB_OK | MB_ICONINFORMATION);
            return 0;
        default: return 0;
        }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WindowProc; wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) return 1;
    HWND hwnd = CreateWindowExW(0, kClassName, L"BlueEnd — Nintendo Wii U Emulator",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700,
        nullptr, BuildMenus(), instance, nullptr);
    if (!hwnd) return 2;
    ShowWindow(hwnd, show); UpdateWindow(hwnd);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

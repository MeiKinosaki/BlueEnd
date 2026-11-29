#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <filesystem>
#include <string>
#include <vector>
#include "library/game_library.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace {
using blueend::library::GameEntry;
using blueend::library::GameLibrary;
constexpr wchar_t kClassName[] = L"BlueEndMainWindow";
constexpr int ID_ADD_FOLDER = 1001;
constexpr int ID_REFRESH = 1002;
constexpr int ID_TOGGLE_FAVORITE = 1003;
constexpr int ID_EXIT = 1004;
constexpr int ID_ABOUT = 1005;
constexpr int IDC_GAME_LIST = 2001;
constexpr int IDC_STATUS = 2002;

HWND g_list{};
HWND g_status{};
GameLibrary g_library;
std::vector<GameEntry> g_entries;
std::filesystem::path g_config_path;

std::filesystem::path ConfigPath() {
    PWSTR app_data = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &app_data)))
        return {};
    std::filesystem::path dir = std::filesystem::path(app_data) / L"BlueEnd";
    CoTaskMemFree(app_data);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return {};
    return dir / L"library.ini";
}
void SetStatus(const std::wstring& value) {
    if (g_status) SetWindowTextW(g_status, value.c_str());
}
void AddColumn(int index, const wchar_t* title, int width) {
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    col.pszText = const_cast<wchar_t*>(title);
    col.cx = width;
    col.iSubItem = index;
    ListView_InsertColumn(g_list, index, &col);
}
void RefreshLibrary() {
    if (!g_list) return;
    g_entries = g_library.scan();
    ListView_DeleteAllItems(g_list);
    for (std::size_t i = 0; i < g_entries.size(); ++i) {
        const auto& entry = g_entries[i];
        const std::wstring title = entry.path.filename().wstring();
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = const_cast<wchar_t*>(title.c_str());
        ListView_InsertItem(g_list, &item);

        const std::wstring format = entry.is_directory ? L"Extracted title candidate" :
            (entry.format == blueend::library::GameFormat::Rpx ? L"RPX" :
             entry.format == blueend::library::GameFormat::Wud ? L"WUD" :
             entry.format == blueend::library::GameFormat::Wux ? L"WUX" : L"Unknown");
        const std::wstring location = entry.path.parent_path().wstring();
        const std::wstring favorite = g_library.is_favorite(entry.path) ? L"Yes" : L"No";
        ListView_SetItemText(g_list, static_cast<int>(i), 1, const_cast<wchar_t*>(format.c_str()));
        ListView_SetItemText(g_list, static_cast<int>(i), 2, const_cast<wchar_t*>(location.c_str()));
        ListView_SetItemText(g_list, static_cast<int>(i), 3, const_cast<wchar_t*>(favorite.c_str()));
    }
    SetStatus(std::to_wstring(g_entries.size()) + L" item(s) found. Game loading is not implemented.");
}
void SaveLibrary() {
    if (!g_config_path.empty() && !g_library.save_config(g_config_path))
        SetStatus(L"Could not save library configuration.");
}
void AddGameFolder(HWND owner) {
    BROWSEINFOW info{};
    info.hwndOwner = owner;
    info.lpszTitle = L"Select a folder containing Wii U games";
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&info);
    if (!selected) return;
    wchar_t path[MAX_PATH]{};
    const bool ok = SHGetPathFromIDListW(selected, path) != FALSE;
    CoTaskMemFree(selected);
    if (!ok || path[0] == L'\0') return;
    g_library.add_directory(path);
    SaveLibrary();
    RefreshLibrary();
}
void ToggleFavorite() {
    const int selected = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    if (selected < 0 || static_cast<std::size_t>(selected) >= g_entries.size()) {
        SetStatus(L"Select a game first.");
        return;
    }
    const auto& path = g_entries[static_cast<std::size_t>(selected)].path;
    g_library.set_favorite(path, !g_library.is_favorite(path));
    SaveLibrary();
    RefreshLibrary();
}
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
    AppendMenuW(file, MF_STRING, ID_ADD_FOLDER, L"Add game directory...");
    AppendMenuW(file, MF_STRING, ID_REFRESH, L"Refresh library");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_EXIT, L"Exit");

    HMENU emulation = AddMenu(root, L"Emulation");
    AddUnavailable(emulation, L"Start");
    AddUnavailable(emulation, L"Pause");
    AddUnavailable(emulation, L"Stop");
    AddUnavailable(emulation, L"Save state");
    AddUnavailable(emulation, L"Load state");

    const wchar_t* groups[] = {L"Options", L"CPU", L"Graphics", L"Audio",
        L"Input", L"GamePad", L"System", L"Tools", L"Debug"};
    for (const auto* name : groups) {
        HMENU menu = AddMenu(root, name);
        AddUnavailable(menu, L"Not implemented yet");
    }
    HMENU library = AddMenu(root, L"Library");
    AppendMenuW(library, MF_STRING, ID_TOGGLE_FAVORITE, L"Toggle selected favorite");
    HMENU help = AddMenu(root, L"Help");
    AppendMenuW(help, MF_STRING, ID_ABOUT, L"About BlueEnd");
    return root;
}
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
        InitCommonControlsEx(&controls);
        g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_GAME_LIST),
            GetModuleHandleW(nullptr), nullptr);
        if (!g_list) return -1;
        ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
        AddColumn(0, L"Game / Title", 250);
        AddColumn(1, L"Format", 160);
        AddColumn(2, L"Location", 470);
        AddColumn(3, L"Favorite", 90);
        g_status = CreateWindowExW(0, L"STATIC", L"Add a game directory to scan for RPX, WUD and WUX files.",
            WS_CHILD | WS_VISIBLE | SS_LEFT, 8, 8, 700, 22, hwnd,
            reinterpret_cast<HMENU>(IDC_STATUS), GetModuleHandleW(nullptr), nullptr);
        g_config_path = ConfigPath();
        if (!g_config_path.empty()) g_library.load_config(g_config_path);
        RefreshLibrary();
        return 0;
    }
    case WM_SIZE: {
        const int width = LOWORD(lParam), height = HIWORD(lParam);
        if (g_status) MoveWindow(g_status, 8, 8, width - 16, 22, TRUE);
        if (g_list) MoveWindow(g_list, 8, 36, width - 16, height - 44, TRUE);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_ADD_FOLDER: AddGameFolder(hwnd); return 0;
        case ID_REFRESH: RefreshLibrary(); return 0;
        case ID_TOGGLE_FAVORITE: ToggleFavorite(); return 0;
        case ID_EXIT: DestroyWindow(hwnd); return 0;
        case ID_ABOUT:
            MessageBoxW(hwnd, L"BlueEnd 0.0.6b\nIndependent Nintendo Wii U emulator project.\n"
                L"Library browsing is available; game execution is not implemented.",
                L"About BlueEnd", MB_OK | MB_ICONINFORMATION);
            return 0;
        default: return 0;
        }
    case WM_DESTROY:
        SaveLibrary();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) { CoUninitialize(); return 1; }
    HWND hwnd = CreateWindowExW(0, kClassName, L"BlueEnd — Nintendo Wii U Emulator",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700,
        nullptr, BuildMenus(), instance, nullptr);
    if (!hwnd) { CoUninitialize(); return 2; }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}

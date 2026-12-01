#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <gdiplus.h>
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>
#include "library/game_library.hpp"

namespace {
using blueend::library::GameEntry;
using blueend::library::GameLibrary;
constexpr wchar_t kClassName[] = L"BlueEndMainWindow";
constexpr int ID_ADD_FOLDER = 1001, ID_REFRESH = 1002, ID_TOGGLE_FAVORITE = 1003;
constexpr int ID_FAVORITES_ONLY = 1004, ID_REMOVE_SOURCE = 1005, ID_SET_COVER_FOLDER = 1006;
constexpr int ID_EXIT = 1007, ID_ABOUT = 1008, ID_VIEW_GRID = 1009;
constexpr int ID_SORT_NAME = 1010, ID_SORT_TITLE_ID = 1011;
constexpr int IDC_SEARCH = 2003;
constexpr int IDC_GAME_LIST = 2001, IDC_STATUS = 2002;
HWND g_list{}, g_status{}, g_search{}, g_details{};
bool g_sort_by_id = false;
HIMAGELIST g_cover_images{};
ULONG_PTR g_gdiplus_token{};
bool g_grid_view = false;
HMENU g_library_menu{};
GameLibrary g_library;
std::vector<GameEntry> g_entries;
std::filesystem::path g_config_path;
bool g_favorites_only = false;
std::filesystem::path ConfigPath() {
    PWSTR app_data = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &app_data))) return {};
    std::filesystem::path dir = std::filesystem::path(app_data) / L"BlueEnd";
    CoTaskMemFree(app_data);
    std::error_code ec; std::filesystem::create_directories(dir, ec);
    if (ec) return {};
    return dir / L"library.ini";
}
std::wstring Utf8ToWide(const std::string& value) {
    if (value.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0);
    if (count <= 0) return std::filesystem::path(value).wstring();
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, result.data(), count);
    result.pop_back(); return result;
}
void SetStatus(const std::wstring& value) { if (g_status) SetWindowTextW(g_status, value.c_str()); }
void AddColumn(int index, const wchar_t* title, int width) {
    LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    col.pszText = const_cast<wchar_t*>(title); col.cx = width; col.iSubItem = index;
    ListView_InsertColumn(g_list, index, &col);
}
void RefreshLibrary() {
    if (!g_list) return;
    g_entries = g_library.scan(g_favorites_only);
    if (g_sort_by_id) std::stable_sort(g_entries.begin(), g_entries.end(), [](const GameEntry& a, const GameEntry& b) { return a.title_id < b.title_id; });
    wchar_t query_buffer[256]{};
    if (g_search) GetWindowTextW(g_search, query_buffer, static_cast<int>(std::size(query_buffer)));
    const std::wstring query(query_buffer);
    const auto contains_query = [&query](const GameEntry& entry) {
        if (query.empty()) return true;
        std::wstring name = Utf8ToWide(entry.display_name);
        std::wstring id = Utf8ToWide(entry.title_id);
        std::transform(name.begin(), name.end(), name.begin(), towlower);
        std::wstring needle = query;
        std::transform(needle.begin(), needle.end(), needle.begin(), towlower);
        std::transform(id.begin(), id.end(), id.begin(), towlower);
        return name.find(needle) != std::wstring::npos || id.find(needle) != std::wstring::npos;
    };
    g_entries.erase(std::remove_if(g_entries.begin(), g_entries.end(), [&](const GameEntry& entry) { return !contains_query(entry); }), g_entries.end());
    if (g_cover_images) ImageList_RemoveAll(g_cover_images);
    ListView_DeleteAllItems(g_list);
    for (std::size_t i = 0; i < g_entries.size(); ++i) {
        const auto& entry = g_entries[i];
        const std::wstring title = Utf8ToWide(entry.display_name);
        LVITEMW item{}; item.mask = LVIF_TEXT; item.iItem = static_cast<int>(i);
        item.pszText = const_cast<wchar_t*>(title.c_str());
        item.iImage = -1;
        if (g_cover_images && !entry.cover_path.empty()) {
            Gdiplus::Bitmap bitmap(entry.cover_path.c_str());
            if (bitmap.GetLastStatus() == Gdiplus::Ok) {
                HBITMAP cover_bitmap{};
                if (bitmap.GetHBITMAP(Gdiplus::Color(255, 255, 255), &cover_bitmap) == Gdiplus::Ok && cover_bitmap) {
                    const int image_index = ImageList_Add(g_cover_images, cover_bitmap, nullptr);
                    if (image_index >= 0) { item.mask |= LVIF_IMAGE; item.iImage = image_index; }
                    DeleteObject(cover_bitmap);
                }
            }
        }
        ListView_InsertItem(g_list, &item);
        const std::wstring format = entry.is_directory ? L"Extracted title" :
            (entry.format == blueend::library::GameFormat::Rpx ? L"RPX" :
             entry.format == blueend::library::GameFormat::Wud ? L"WUD" : L"WUX");
        const std::wstring id = Utf8ToWide(entry.title_id);
        const std::wstring cover = entry.cover_path.empty() ? L"Not found" : L"Found";
        const std::wstring location = entry.path.parent_path().wstring();
        const std::wstring favorite = g_library.is_favorite(entry.path) ? L"Yes" : L"No";
        ListView_SetItemText(g_list, static_cast<int>(i), 1, const_cast<wchar_t*>(format.c_str()));
        ListView_SetItemText(g_list, static_cast<int>(i), 2, const_cast<wchar_t*>(id.c_str()));
        ListView_SetItemText(g_list, static_cast<int>(i), 3, const_cast<wchar_t*>(cover.c_str()));
        ListView_SetItemText(g_list, static_cast<int>(i), 4, const_cast<wchar_t*>(location.c_str()));
        ListView_SetItemText(g_list, static_cast<int>(i), 5, const_cast<wchar_t*>(favorite.c_str()));
    }
    const auto cover_dir = g_library.cover_directory().empty() ? L"No cover folder selected." :
        (L"Cover folder: " + g_library.cover_directory().wstring());
    SetStatus(std::to_wstring(g_entries.size()) + L" item(s). " + cover_dir);
}
void SaveLibrary() {
    if (!g_config_path.empty() && !g_library.save_config(g_config_path))
        SetStatus(L"Could not save library configuration.");
}
void SelectFolder(HWND owner, const wchar_t* prompt, bool cover_folder) {
    BROWSEINFOW info{}; info.hwndOwner = owner; info.lpszTitle = prompt;
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&info);
    if (!selected) return;
    wchar_t path[MAX_PATH]{}; const bool ok = SHGetPathFromIDListW(selected, path) != FALSE;
    CoTaskMemFree(selected);
    if (!ok || path[0] == L'\0') return;
    if (cover_folder) g_library.set_cover_directory(path);
    else g_library.add_directory(path);
    SaveLibrary(); RefreshLibrary();
}
void ToggleFavorite() {
    const int selected = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    if (selected < 0 || static_cast<std::size_t>(selected) >= g_entries.size()) {
        SetStatus(L"Select a title first."); return;
    }
    const auto& path = g_entries[static_cast<std::size_t>(selected)].path;
    g_library.set_favorite(path, !g_library.is_favorite(path)); SaveLibrary(); RefreshLibrary();
}
bool IsWithin(const std::filesystem::path& child, const std::filesystem::path& parent) {
    auto c = child.begin(), p = parent.begin();
    for (; p != parent.end(); ++p, ++c) if (c == child.end() || *c != *p) return false;
    return true;
}
void RemoveSelectedSource(HWND owner) {
    const int selected = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    if (selected < 0 || static_cast<std::size_t>(selected) >= g_entries.size()) {
        SetStatus(L"Select a title first."); return;
    }
    const auto game_path = g_entries[static_cast<std::size_t>(selected)].path.lexically_normal();
    std::filesystem::path source; std::size_t longest = 0;
    for (const auto& directory : g_library.directories()) {
        const auto root = directory.lexically_normal();
        if (IsWithin(game_path, root) && static_cast<std::size_t>(std::distance(root.begin(), root.end())) > longest) {
            source = root; longest = static_cast<std::size_t>(std::distance(root.begin(), root.end()));
        }
    }
    if (source.empty()) { SetStatus(L"Could not identify the registered source directory."); return; }
    const auto message = L"Remove this directory from the BlueEnd library?\n\n" + source.wstring() +
        L"\n\nFiles on disk will NOT be deleted.";
    if (MessageBoxW(owner, message.c_str(), L"Remove library directory", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    g_library.remove_directory(source); SaveLibrary(); RefreshLibrary();
}
HMENU AddMenu(HMENU root, const wchar_t* title) {
    HMENU menu = CreatePopupMenu(); AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(menu), title); return menu;
}
void AddUnavailable(HMENU menu, const wchar_t* label) { AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, label); }
HMENU BuildMenus() {
    HMENU root = CreateMenu(); HMENU file = AddMenu(root, L"File");
    AppendMenuW(file, MF_STRING, ID_ADD_FOLDER, L"Add game directory...");
    AppendMenuW(file, MF_STRING, ID_REFRESH, L"Refresh library");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr); AppendMenuW(file, MF_STRING, ID_EXIT, L"Exit");
    HMENU emulation = AddMenu(root, L"Emulation");
    AddUnavailable(emulation, L"Start"); AddUnavailable(emulation, L"Pause"); AddUnavailable(emulation, L"Stop");
    AddUnavailable(emulation, L"Save state"); AddUnavailable(emulation, L"Load state");
    const wchar_t* groups[] = {L"Options", L"CPU", L"Graphics", L"Audio", L"Input", L"GamePad", L"System", L"Tools", L"Debug"};
    for (const auto* name : groups) { HMENU menu = AddMenu(root, name); AddUnavailable(menu, L"Not implemented yet"); }
    g_library_menu = AddMenu(root, L"Library");
    AppendMenuW(g_library_menu, MF_STRING, ID_TOGGLE_FAVORITE, L"Toggle selected favorite");
    AppendMenuW(g_library_menu, MF_STRING, ID_FAVORITES_ONLY, L"Show favorites only");
    AppendMenuW(g_library_menu, MF_STRING, ID_REMOVE_SOURCE, L"Remove selected game's source directory...");
    AppendMenuW(g_library_menu, MF_STRING, ID_SET_COVER_FOLDER, L"Set local cover folder...");
    AppendMenuW(g_library_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(g_library_menu, MF_STRING, ID_VIEW_GRID, L"Toggle grid / details view");
    HMENU sort = AddMenu(root, L"Sort");
    AppendMenuW(sort, MF_STRING, ID_SORT_NAME, L"By game name");
    AppendMenuW(sort, MF_STRING, ID_SORT_TITLE_ID, L"By Title ID");
    HMENU help = AddMenu(root, L"Help"); AppendMenuW(help, MF_STRING, ID_ABOUT, L"About BlueEnd");
    return root;
}
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES}; InitCommonControlsEx(&controls);
        g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_GAME_LIST)), GetModuleHandleW(nullptr), nullptr);
        if (!g_list) return -1;
        ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
        g_cover_images = ImageList_Create(96, 128, ILC_COLOR32, 16, 16);
        if (g_cover_images) ListView_SetImageList(g_list, g_cover_images, LVSIL_NORMAL);
        AddColumn(0, L"Game / Title", 240); AddColumn(1, L"Format", 115); AddColumn(2, L"Title ID", 160);
        AddColumn(3, L"Cover", 85); AddColumn(4, L"Location", 420); AddColumn(5, L"Favorite", 80);
        g_search = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            8, 8, 320, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH)),
            GetModuleHandleW(nullptr), nullptr);
        g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
            340, 8, 700, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS)),
            GetModuleHandleW(nullptr), nullptr);
        g_details = CreateWindowExW(0, L"STATIC", L"Select a title to view details.",
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            8, 38, 1000, 52, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        g_config_path = ConfigPath(); if (!g_config_path.empty()) g_library.load_config(g_config_path);
        RefreshLibrary(); return 0;
    }
    case WM_NOTIFY: {
        const auto* header = reinterpret_cast<const NMHDR*>(lParam);
        if (header && header->hwndFrom == g_list && header->code == LVN_ITEMCHANGED) {
            const auto* change = reinterpret_cast<const NMLISTVIEW*>(lParam);
            if ((change->uNewState & LVIS_SELECTED) && change->iItem >= 0 &&
                static_cast<std::size_t>(change->iItem) < g_entries.size()) {
                const auto& entry = g_entries[static_cast<std::size_t>(change->iItem)];
                const std::wstring details = L"Name: " + Utf8ToWide(entry.display_name) +
                    L"   |   Title ID: " + Utf8ToWide(entry.title_id) +
                    L"   |   Format: " + Utf8ToWide(blueend::library::format_name(entry.format)) +
                    L"\nPath: " + entry.path.wstring();
                if (g_details) SetWindowTextW(g_details, details.c_str());
            }
        }
        return 0;
    }
    case WM_SIZE: {
        const int width = LOWORD(lParam), height = HIWORD(lParam);
        if (g_search) MoveWindow(g_search, 8, 8, 320, 24, TRUE);
        if (g_status) MoveWindow(g_status, 340, 8, std::max(0, width - 348), 24, TRUE);
        if (g_details) MoveWindow(g_details, 8, 38, std::max(0, width - 16), 52, TRUE);
        if (g_list) MoveWindow(g_list, 8, 98, std::max(0, width - 16), std::max(0, height - 106), TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_SEARCH && HIWORD(wParam) == EN_CHANGE) {
            RefreshLibrary();
            return 0;
        }
        switch (LOWORD(wParam)) {
        case ID_ADD_FOLDER: SelectFolder(hwnd, L"Select a folder containing Wii U games", false); return 0;
        case ID_SET_COVER_FOLDER: SelectFolder(hwnd, L"Select a folder containing local cover images", true); return 0;
        case ID_REFRESH: RefreshLibrary(); return 0;
        case ID_SORT_NAME: g_sort_by_id = false; RefreshLibrary(); return 0;
        case ID_SORT_TITLE_ID: g_sort_by_id = true; RefreshLibrary(); return 0;
        case ID_TOGGLE_FAVORITE: ToggleFavorite(); return 0;
        case ID_FAVORITES_ONLY:
            g_favorites_only = !g_favorites_only;
            CheckMenuItem(g_library_menu, ID_FAVORITES_ONLY, MF_BYCOMMAND | (g_favorites_only ? MF_CHECKED : MF_UNCHECKED));
            RefreshLibrary(); return 0;
        case ID_REMOVE_SOURCE: RemoveSelectedSource(hwnd); return 0;
        case ID_VIEW_GRID:
            g_grid_view = !g_grid_view;
            SetWindowLongPtrW(g_list, GWL_STYLE, (GetWindowLongPtrW(g_list, GWL_STYLE) & ~LVS_TYPEMASK) |
                (g_grid_view ? LVS_ICON : LVS_REPORT));
            CheckMenuItem(g_library_menu, ID_VIEW_GRID, MF_BYCOMMAND | (g_grid_view ? MF_CHECKED : MF_UNCHECKED));
            RefreshLibrary(); return 0;
        case ID_EXIT: DestroyWindow(hwnd); return 0;
        case ID_ABOUT:
            MessageBoxW(hwnd, L"BlueEnd 0.0.11b\nIndependent Nintendo Wii U emulator project.\n"
                L"Local covers, library search and sorting are available; game execution is not implemented.",
                L"About BlueEnd", MB_OK | MB_ICONINFORMATION); return 0;
        default: return 0;
        }
    case WM_DESTROY: SaveLibrary(); if (g_cover_images) ImageList_Destroy(g_cover_images); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gdiplus_input;
    if (Gdiplus::GdiplusStartup(&g_gdiplus_token, &gdiplus_input, nullptr) != Gdiplus::Ok) g_gdiplus_token = 0;
    WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc = WindowProc; wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1); wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) { if (g_gdiplus_token) Gdiplus::GdiplusShutdown(g_gdiplus_token); CoUninitialize(); return 1; }
    HWND hwnd = CreateWindowExW(0, kClassName, L"BlueEnd — Nintendo Wii U Emulator",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700, nullptr, BuildMenus(), instance, nullptr);
    if (!hwnd) { if (g_gdiplus_token) Gdiplus::GdiplusShutdown(g_gdiplus_token); CoUninitialize(); return 2; }
    ShowWindow(hwnd, show); UpdateWindow(hwnd); MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (g_gdiplus_token) Gdiplus::GdiplusShutdown(g_gdiplus_token);
    CoUninitialize(); return static_cast<int>(msg.wParam);
}

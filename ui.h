#pragma once
// Settings window. This file is included from main.cpp
#include <commctrl.h>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

static HFONT uiFont;
static HWND exList, pickButton;
static bool pickReady = false;

enum { ID_SLIDER = 200, ID_VALUE = 220, ID_CHECK = 240, ID_AUTOSTART = 250, ID_PICK, ID_REMOVE, ID_UPDATE, ID_RESET };
static const int SLIDERS = sizeof(sliders) / sizeof(sliders[0]);
static const int CHECKS = sizeof(checks) / sizeof(checks[0]);

static void fillExclude() {
    SendMessageW(exList, LB_RESETCONTENT, 0, 0);
    for (const std::wstring& e : cfg.exclude) SendMessageW(exList, LB_ADDSTRING, 0, (LPARAM)e.c_str());
}

static void showValues(HWND h) {
    for (int i = 0; i < SLIDERS; i++) {
        SendDlgItemMessageW(h, ID_SLIDER + i, TBM_SETPOS, TRUE, *sliders[i].value);
        SetDlgItemTextW(h, ID_VALUE + i, (std::to_wstring(*sliders[i].value) + L"%").c_str());
    }
    for (int i = 0; i < CHECKS; i++) CheckDlgButton(h, ID_CHECK + i, *checks[i].value ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, ID_AUTOSTART, autostartOn() ? BST_CHECKED : BST_UNCHECKED);
}

static HWND control(HWND parent, const wchar_t* cls, const std::wstring& text, DWORD style, int x, int y, int w, int h, int id) {
    float k = dpiScale(parent);
    HWND c = CreateWindowExW(wcscmp(cls, L"LISTBOX") ? 0 : WS_EX_CLIENTEDGE, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style,
                             (int)(x * k), (int)(y * k), (int)(w * k), (int)(h * k), parent, (HMENU)(INT_PTR)id,
                             GetModuleHandleW(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)uiFont, TRUE);
    return c;
}

static void buildControls(HWND h) {
    int y = 14;
    for (int i = 0; i < SLIDERS; i++, y += 38) {
        std::wstring key = std::wstring(L"s_") + sliders[i].name;
        control(h, L"STATIC", tr(key.c_str()), 0, 14, y + 6, 160, 20, -1);
        control(h, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 175, y, 190, 30, ID_SLIDER + i);
        SendDlgItemMessageW(h, ID_SLIDER + i, TBM_SETRANGE, TRUE, MAKELPARAM(sliders[i].min, sliders[i].max));
        control(h, L"STATIC", L"", 0, 372, y + 6, 46, 20, ID_VALUE + i);
    }
    y += 6;
    for (int i = 0; i < CHECKS; i++, y += 26) {
        std::wstring key = std::wstring(L"s_") + checks[i].name;
        control(h, L"BUTTON", tr(key.c_str()), BS_AUTOCHECKBOX | WS_TABSTOP, 14, y, 400, 22, ID_CHECK + i);
    }
    control(h, L"BUTTON", tr(L"autostart"), BS_AUTOCHECKBOX | WS_TABSTOP, 14, y, 400, 22, ID_AUTOSTART);

    control(h, L"STATIC", tr(L"s_except"), 0, 440, 18, 260, 40, -1);
    exList = control(h, L"LISTBOX", L"", WS_VSCROLL | WS_TABSTOP | LBS_NOINTEGRALHEIGHT, 440, 60, 260, 170, 0);
    pickButton = control(h, L"BUTTON", tr(L"s_pick"), BS_PUSHBUTTON | WS_TABSTOP, 440, 238, 260, 30, ID_PICK);
    control(h, L"BUTTON", tr(L"s_remove"), BS_PUSHBUTTON | WS_TABSTOP, 440, 274, 260, 30, ID_REMOVE);
    control(h, L"BUTTON", std::wstring(tr(L"update")) + L" (" + APP_VERSION + L")", BS_PUSHBUTTON | WS_TABSTOP, 440, 370, 260, 30, ID_UPDATE);
    control(h, L"BUTTON", tr(L"s_reset"), BS_PUSHBUTTON | WS_TABSTOP, 440, 406, 260, 30, ID_RESET);
    fillExclude();
    showValues(h);
}

static void stopPicking() {
    picking = false;
    if (pickButton) SetWindowTextW(pickButton, tr(L"s_pick"));
}

// called every frame while the user chooses a window with the mouse
static void pickStep() {
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { stopPicking(); return; }
    bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (!down) { pickReady = true; return; }
    if (!pickReady) return;
    POINT p;
    GetCursorPos(&p);
    HWND w = GetAncestor(WindowFromPoint(p), GA_ROOT);
    wchar_t cls[64] = L"";
    GetClassNameW(w, cls, 64);
    std::wstring c = cls;
    stopPicking();
    if (w == settingsWnd || c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd") return;
    std::wstring name = programName(w);
    if (name.empty()) return;
    cfg.exclude.insert(name);
    saveSettings();
    fillExclude();
}

static LRESULT CALLBACK SettingsProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_HSCROLL) {
        int i = GetDlgCtrlID((HWND)lp) - ID_SLIDER;
        if (i >= 0 && i < SLIDERS) {
            int v = (int)SendMessageW((HWND)lp, TBM_GETPOS, 0, 0);
            if (v != *sliders[i].value) {
                *sliders[i].value = v;
                if (sliders[i].value == &cfg.height || sliders[i].value == &cfg.uneven) shapeVersion++;
                SetDlgItemTextW(h, ID_VALUE + i, (std::to_wstring(v) + L"%").c_str());
                saveSettings();
            }
        }
        return 0;
    }
    if (msg == WM_COMMAND) {
        int id = LOWORD(wp);
        if (id >= ID_CHECK && id < ID_CHECK + CHECKS) {
            *checks[id - ID_CHECK].value = IsDlgButtonChecked(h, id) == BST_CHECKED;
            saveSettings();
        }
        if (id == ID_AUTOSTART) toggleAutostart();
        if (id == ID_PICK) {
            picking = true;
            pickReady = false;
            SetWindowTextW(pickButton, tr(L"s_picking"));
        }
        if (id == ID_REMOVE) {
            int sel = (int)SendMessageW(exList, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)cfg.exclude.size()) {
                auto it = cfg.exclude.begin();
                std::advance(it, sel);
                cfg.exclude.erase(it);
                saveSettings();
                fillExclude();
            }
        }
        if (id == ID_UPDATE) startCheck();
        if (id == ID_RESET) {
            std::set<std::wstring> keep = cfg.exclude;
            cfg = Settings();
            cfg.exclude = keep;
            shapeVersion++;
            saveSettings();
            showValues(h);
        }
        return 0;
    }
    if (msg == WM_CTLCOLORSTATIC) {
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    if (msg == WM_DESTROY) {
        picking = false;
        settingsWnd = nullptr;
        pickButton = nullptr;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void openSettings() {
    if (settingsWnd) {
        ShowWindow(settingsWnd, SW_RESTORE);
        SetForegroundWindow(settingsWnd);
        return;
    }
    static bool registered = false;
    if (!registered) {
        INITCOMMONCONTROLSEX ic = { sizeof(ic), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
        InitCommonControlsEx(&ic);
        WNDCLASSW wc = {};
        wc.lpfnWndProc = SettingsProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"SnowSettings";
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
        RegisterClassW(&wc);
        registered = true;
    }
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    settingsWnd = CreateWindowExW(0, L"SnowSettings", tr(L"settings"), style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!settingsWnd) return;
    float k = dpiScale(settingsWnd);
    if (uiFont) DeleteObject(uiFont);
    uiFont = CreateFontW(-(int)(15 * k), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    RECT r = { 0, 0, (int)(716 * k), (int)(450 * k) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetDpiForWindow(settingsWnd));
    SetWindowPos(settingsWnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    buildControls(settingsWnd);
    ShowWindow(settingsWnd, SW_SHOW);
    SetForegroundWindow(settingsWnd);
}

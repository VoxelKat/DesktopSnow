#pragma once
// Settings window. This file is included from main.cpp

#ifdef _MSC_VER
#pragma comment(lib, "uxtheme.lib")
#endif

static ui::Gui gui;
static bool pickReady = false, paletteOpen = false, capturingKeys = false;
static int page = 0, listScroll = 0, langScroll = 0;
static bool langOpen = false;
static float hue = 0, sat = 0, val = 1;
#ifdef _MSC_VER
#pragma comment(lib, "comdlg32.lib")
#endif
static const int SET_W = 740, SET_H = 510, SIDE = 190;

// dark or light: from settings, "auto" follows Windows
static bool isDark() {
    if (cfg.theme == 1) return false;
    if (cfg.theme == 2) return true;
    return ui::windowsIsDark();
}

// makes the right click menu dark or light (uxtheme functions without names)
static void applyMenuTheme() {
    HMODULE lib = LoadLibraryW(L"uxtheme.dll");
    if (!lib) return;
    typedef int(WINAPI* SetMode)(int);
    typedef void(WINAPI* Flush)();
    SetMode mode = (SetMode)(void*)GetProcAddress(lib, MAKEINTRESOURCEA(135));
    Flush flush = (Flush)(void*)GetProcAddress(lib, MAKEINTRESOURCEA(136));
    if (mode && flush) {
        mode(isDark() ? 2 : 3);
        flush();
    }
}

static void hsvFromColor(unsigned c) {
    float r = ((c >> 16) & 255) / 255.0f, g = ((c >> 8) & 255) / 255.0f, b = (c & 255) / 255.0f;
    float hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b)), d = hi - lo;
    val = hi;
    sat = hi > 0 ? d / hi : 0;
    if (d <= 0) hue = 0;
    else if (hi == r) hue = std::fmod((g - b) / d + 6, 6.0f) / 6;
    else if (hi == g) hue = ((b - r) / d + 2) / 6;
    else hue = ((r - g) / d + 4) / 6;
}

static unsigned colorFromHsv(float h, float s, float v) {
    auto part = [&](float n) {
        float k = std::fmod(n + h * 6, 6.0f);
        return (unsigned)(255 * (v - v * s * std::max(0.0f, std::min(1.0f, std::min(k, 4 - k)))));
    };
    return (part(5) << 16) | (part(3) << 8) | part(1);
}

const int LANG_ROWS = 7;

// language list that opens inside the window
static void languageList() {
    std::vector<std::wstring> codes = langList();
    codes.insert(codes.begin(), L"");  // auto
    int count = (int)codes.size(), rows = std::min(count, LANG_ROWS);
    langScroll = std::max(0, std::min(langScroll, count - rows));
    gui.click(ui::RectF(0, 0, SET_W, SET_H), [] { langOpen = false; });  // click outside closes it
    ui::RectF box(SIDE + 290.0f, 222, 230, rows * 34.0f + 8);
    gui.box(box, 10, gui.t.card);
    gui.frame(box, 10, gui.t.accent, 1.2f);
    for (int i = 0; i < rows; i++) {
        std::wstring code = codes[i + langScroll], name = tr(L"lang_auto");
        if (!code.empty()) {
            std::map<std::wstring, std::wstring> t;
            readLang(code, t);
            name = t.count(L"name") ? t[L"name"] : code;
        }
        ui::RectF r(box.X + 4, box.Y + 4 + i * 34.0f, box.Width - 8, 34);
        if (gui.hover(r)) gui.box(r, 7, gui.t.line);
        bool chosen = chosenLang == code;
        gui.text(ui::RectF(r.X + 12, r.Y, r.Width - 40, r.Height), name, 14, gui.t.text, chosen);
        if (chosen) gui.text(ui::RectF(r.X, r.Y, r.Width - 10, r.Height), L"\u2713", 15, gui.t.accent, true, 2);
        gui.click(r, [code] {
            langOpen = false;
            setLang(code);
            updateTip();
            SetWindowTextW(gui.hwnd, tr(L"settings"));
        });
    }
}

// warning before installing from a file, "No" is the big button
static void fileDialog() {
    gui.regions.clear();  // nothing behind can be clicked
    Gdiplus::SolidBrush dim(ui::Color(150, 0, 0, 0));
    gui.g->FillRectangle(&dim, 0, 0, SET_W, SET_H);
    ui::RectF box(SET_W / 2 - 220.0f, SET_H / 2 - 130.0f, 440, 260);
    gui.box(box, 14, gui.t.card);
    gui.frame(box, 14, gui.t.line);
    gui.text(ui::RectF(box.X + 24, box.Y + 22, box.Width - 48, 70), tr(L"up_warn"), 15, gui.t.text, false, 1, true);
    const wchar_t* key = fileTrust == 1 ? L"up_warn_ok" : fileTrust == 0 ? L"up_warn_bad" : L"up_warn_offline";
    ui::Color color = fileTrust == 1 ? ui::Color(255, 60, 180, 110) : fileTrust == 0 ? ui::Color(255, 232, 90, 90) : ui::Color(255, 232, 150, 50);
    gui.text(ui::RectF(box.X + 24, box.Y + 108, box.Width - 48, 72), tr(key), 13, color, true, 1, true);
    float y = box.Y + 200;
    gui.button(ui::RectF(box.X + 70, y, 140, 38), tr(L"yes"), false, [] {
        askFile = false;
        installNow();
    });
    gui.button(ui::RectF(box.X + 230, y, 140, 38), tr(L"no"), true, [] {
        askFile = false;
        setUpdate(UP_IDLE);
    });
}

static void chooseFile() {
    wchar_t path[1024] = L"";
    OPENFILENAMEW f = { sizeof(f) };
    f.hwndOwner = gui.hwnd;
    f.lpstrFilter = L"Desktop Snow (*.zip, *.exe)\0*.zip;*.exe\0";
    f.lpstrFile = path;
    f.nMaxFile = 1024;
    f.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&f)) startFile(path);
}

// check button (it changes color and text) and the small "from file" button next to it
static void updateButtons(float x, float y) {
    ui::RectF main(x, y, 428, 40), side(x + 431, y, 49, 40);
    ui::Color fill = gui.t.accent;
    std::wstring label = tr(L"update");
    if (upState == UP_CHECKING) label = tr(L"up_checking");
    if (upState == UP_LOADING) label = tr(L"up_loading");
    if (upState == UP_FILE_WAIT) label = tr(L"up_file_check");
    if (upState == UP_LATEST) { label = tr(L"up_latest"); fill = ui::Color(255, 46, 164, 92); }
    if (upState == UP_NEW) { label = std::wstring(tr(L"up_get")) + L" " + newTag; fill = ui::Color(255, 232, 138, 36); }
    if (upState == UP_FILE_READY) {
        label = fileVersion.empty() ? std::wstring(tr(L"up_install_file")) : std::wstring(tr(L"up_get")) + L" " + fileVersion;
        fill = ui::Color(255, 232, 138, 36);
    }
    if (upState == UP_FAIL || upState == UP_FILE_BAD) { label = tr(failText); fill = ui::Color(255, 214, 72, 72); }

    // one button cut in two parts
    Gdiplus::GraphicsPath whole;
    ui::roundPath(whole, ui::RectF(x, y, 480, 40), 8);
    gui.g->SetClip(&whole);
    Gdiplus::SolidBrush a(fill), b(gui.t.accent);
    gui.g->FillRectangle(&a, main);
    gui.g->FillRectangle(&b, side);
    Gdiplus::SolidBrush light(ui::Color(35, 255, 255, 255));
    if (gui.hover(main) && !updateBusy()) gui.g->FillRectangle(&light, main);
    if (gui.hover(side)) gui.g->FillRectangle(&light, side);
    gui.g->ResetClip();
    gui.text(main, label, 14, ui::Color(255, 255, 255, 255), true, 1);

    // folder picture
    float fx = side.X + 13, fy = side.Y + 11;
    gui.box(ui::RectF(fx, fy, 11, 7), 2, ui::Color(255, 232, 170, 60));
    gui.box(ui::RectF(fx, fy + 3, 23, 16), 2, ui::Color(255, 255, 208, 100));
    gui.box(ui::RectF(fx + 4, fy + 14, 15, 5), 2, ui::Color(255, 70, 150, 230));

    gui.click(main, [] {
        if (upState == UP_NEW) startDownload();
        else if (upState == UP_FILE_READY) askFile = true;
        else startCheck();
    });
    gui.click(side, [] { if (!updateBusy()) chooseFile(); });
    if (gui.hover(side)) {
        ui::RectF tip(x + 310, y - 36, 170, 28);
        gui.box(tip, 7, gui.t.back);
        gui.frame(tip, 7, gui.t.accent);
        gui.text(tip, tr(L"up_file"), 13, gui.t.text, false, 1);
    }
}

static void sliderRow(int n, float y) {
    const Field& f = sliders[n];
    std::wstring key = std::wstring(L"s_") + f.name;
    float x = SIDE + 40.0f;
    gui.text(ui::RectF(x, y, 190, 28), tr(key.c_str()), 14, gui.t.text);
    int* value = f.value;
    gui.slider(x + 200, y, 210, *value, f.min, f.max, [value](int v) {
        if (v == *value) return;
        *value = v;
        if (value == &cfg.height || value == &cfg.uneven) shapeVersion++;
    }, [] { saveSettings(); });
    gui.text(ui::RectF(x + 420, y, 60, 28), std::to_wstring(*value) + L"%", 13, gui.t.soft, false, 2);
}

static void switchRow(float y, const wchar_t* key, int* value) {
    gui.toggle(SIDE + 40.0f, y, 480, tr(key), *value != 0, [value] {
        *value = !*value;
        saveSettings();
    });
}

static void card(float y, float height) {
    ui::RectF r(SIDE + 20.0f, y, SET_W - SIDE - 40.0f, height);
    gui.box(r, 12, gui.t.card);
    gui.frame(r, 12, gui.t.line);
}

static void snowPage() {
    card(64, 180);
    for (int i = 0; i < 4; i++) sliderRow(i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 2 : 4, 80 + i * 38.0f);
    card(256, 180);
    int rest[4] = { 3, 5, 6, 7 };  // height, uneven, brush, shake
    for (int i = 0; i < 4; i++) sliderRow(rest[i], 272 + i * 38.0f);
}

static void paintPalette(float x, float y) {
    static const int W = 240, H = 150;  // static: MSVC needs it to use them in a lambda
    Gdiplus::Bitmap bmp(W, H, PixelFormat32bppARGB);
    Gdiplus::BitmapData data;
    Gdiplus::Rect all(0, 0, W, H);
    if (bmp.LockBits(&all, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
        for (int j = 0; j < H; j++) {
            DWORD* row = (DWORD*)((BYTE*)data.Scan0 + j * data.Stride);
            for (int i = 0; i < W; i++) row[i] = 0xFF000000 | colorFromHsv(i / (float)W, j / (float)(H - 1), val);
        }
        bmp.UnlockBits(&data);
    }
    gui.g->DrawImage(&bmp, ui::RectF(x, y, W, H));
    gui.frame(ui::RectF(x + hue * W - 7, y + sat * H - 7, 14, 14), 7, ui::Color(255, 40, 40, 40), 3);
    gui.frame(ui::RectF(x + hue * W - 7, y + sat * H - 7, 14, 14), 7, ui::Color(255, 255, 255, 255), 1.5f);
    auto pick = [x, y](float px, float py, bool) {
        hue = std::max(0.0f, std::min(0.999f, (px - x) / W));
        sat = std::max(0.0f, std::min(1.0f, (py - y) / H));
        cfg.color = (int)colorFromHsv(hue, sat, val);
    };
    gui.region(ui::RectF(x, y, W, H), pick, true, [] { saveSettings(); });
    // brightness
    float bx = x + W + 30, bw = 180;
    gui.text(ui::RectF(bx, y, bw, 24), tr(L"s_bright"), 13, gui.t.soft);
    gui.slider(bx, y + 28, bw, (int)(val * 100), 15, 100, [](int v) {
        val = v / 100.0f;
        cfg.color = (int)colorFromHsv(hue, sat, val);
    }, [] { saveSettings(); });
    gui.button(ui::RectF(bx, y + 80, bw, 34), tr(L"s_white"), false, [] {
        cfg.color = SNOW_WHITE;
        hsvFromColor(cfg.color);
        saveSettings();
    });
}

static void lookPage() {
    float extra = northernDay() ? 32.0f : 0.0f;
    card(64, (paletteOpen ? 270.0f : 100.0f) + extra);
    float x = SIDE + 40.0f;
    gui.text(ui::RectF(x, 76, 200, 34), tr(L"s_color_label"), 14, gui.t.text);
    ui::RectF swatch(x + 250, 79, 28, 28);
    unsigned c = cfg.color;
    gui.box(swatch, 14, ui::Color(255, (c >> 16) & 255, (c >> 8) & 255, c & 255));
    gui.frame(swatch, 14, gui.t.off, 1.5f);
    gui.button(ui::RectF(x + 292, 76, 188, 34), tr(paletteOpen ? L"s_hide" : L"s_color"), false, [] { paletteOpen = !paletteOpen; });
    switchRow(122, L"s_rainbow", &cfg.rainbow);
    if (extra > 0) switchRow(154, L"s_aurora", &cfg.northern);
    if (paletteOpen) paintPalette(x, 164 + extra);

    float y = (paletteOpen ? 350.0f : 180.0f) + extra;
    card(y, 96);
    gui.text(ui::RectF(x, y + 12, 300, 24), tr(L"s_theme"), 14, gui.t.text);
    const wchar_t* names[] = { L"theme_auto", L"theme_light", L"theme_dark" };
    for (int i = 0; i < 3; i++)
        gui.button(ui::RectF(x + i * 162.0f, y + 46, 154, 34), tr(names[i]), cfg.theme == i, [i] {
            cfg.theme = i;
            saveSettings();
            ui::darkTitle(gui.hwnd, isDark());
        });
}

static void funPage() {
    float x = SIDE + 40.0f;
    card(64, 118);
    switchRow(76, L"s_icons", &cfg.icons);
    switchRow(108, L"s_taskbar", &cfg.taskbar);
    switchRow(140, L"s_balls", &cfg.balls);

    card(194, 290);
    gui.text(ui::RectF(x, 204, 480, 40), tr(L"s_except"), 13, gui.t.soft, false, 0, true);
    ui::RectF list(x, 250, 480, 172);
    gui.box(list, 8, gui.t.back);
    const int ROWS = 5;
    int count = (int)cfg.exclude.size();
    listScroll = std::max(0, std::min(listScroll, count - ROWS));
    auto it = cfg.exclude.begin();
    if (count) std::advance(it, listScroll);
    for (int i = 0; i < ROWS && it != cfg.exclude.end(); i++, ++it) {
        float y = 254 + i * 33.0f;
        std::wstring name = *it;
        gui.text(ui::RectF(x + 12, y, 400, 30), name, 14, gui.t.text);
        gui.button(ui::RectF(x + 440, y + 2, 30, 27), L"\u2715", false, [name] {
            EnterCriticalSection(&frameLock);
            cfg.exclude.erase(name);
            LeaveCriticalSection(&frameLock);
            saveSettings();
        });
    }
    if (!count) gui.text(list, tr(L"s_none"), 13, gui.t.soft, false, 1);
    gui.button(ui::RectF(x, 436, 480, 36), tr(picking ? L"s_picking" : L"s_pick"), true, [] {
        picking = true;
        pickReady = false;
        SetTimer(updateWindow, PICK_TIMER, 30, nullptr);
    });
}

static void generalPage() {
    float x = SIDE + 40.0f;
    card(64, 96);
    gui.toggle(x, 76, 480, tr(L"autostart"), autostartOn(), [] { toggleAutostart(); });
    gui.text(ui::RectF(x, 114, 240, 34), tr(L"s_hotkey"), 14, gui.t.text);
    ui::RectF keys(x + 250, 114, 230, 34);
    gui.box(keys, 8, gui.t.back);
    gui.frame(keys, 8, capturingKeys ? gui.t.accent : gui.t.line, capturingKeys ? 2.0f : 1.0f);
    std::wstring shown = capturingKeys ? std::wstring(tr(L"s_press")) : hotkeyText();
    gui.text(keys, shown.empty() ? L"\u2014" : shown, 14, gui.t.text, false, 1);
    gui.click(keys, [] { capturingKeys = true; });

    card(172, 140);
    gui.text(ui::RectF(x, 184, 240, 34), tr(L"language"), 14, gui.t.text);
    std::wstring current = chosenLang.empty() ? tr(L"lang_auto") : tr(L"name");
    gui.button(ui::RectF(x + 250, 184, 230, 34), current + (langOpen ? L"  \u25B4" : L"  \u25BE"), false, [] {
        langOpen = true;
        langScroll = 0;
    });
    gui.button(ui::RectF(x, 228, 480, 34), tr(L"s_langfolder"), false, [] {
        ShellExecuteW(nullptr, L"open", (exeDir() + L"lang").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    gui.text(ui::RectF(x, 268, 480, 36), tr(L"s_langhelp"), 12, gui.t.soft, false, 0, true);

    card(322, 118);
    std::wstring mark = versionMark;  // "SNOWVERSION:v1.2.3|", used here so it stays inside the exe
    std::wstring version = std::wstring(tr(L"s_version")) + L" " + mark.substr(12, mark.size() - 13);
    if (selfTrust == 0) version += std::wstring(L" (") + tr(L"modified") + L")";
    gui.text(ui::RectF(x, 328, 480, 24), version, 13, gui.t.soft);
    gui.toggle(x, 354, 480, tr(L"up_toggle"), cfg.autoUpdate != 0, [] {
        cfg.autoUpdate = !cfg.autoUpdate;
        saveSettings();
    });
    updateButtons(x, 392);
    gui.button(ui::RectF(x, 450, 480, 36), tr(L"s_reset"), false, [] {
        EnterCriticalSection(&frameLock);
        Settings fresh;
        fresh.exclude = cfg.exclude;
        fresh.on = cfg.on;
        cfg = fresh;
        shapeVersion++;
        LeaveCriticalSection(&frameLock);
        hsvFromColor(cfg.color);
        registerHotkey();
        saveSettings();
        ui::darkTitle(gui.hwnd, isDark());
    });
}

static void paintSettings() {
    gui.g->SetClip(ui::RectF(0, 0, SET_W, SET_H));
    Gdiplus::SolidBrush side(gui.t.side);
    gui.g->FillRectangle(&side, 0, 0, SIDE, SET_H);
    gui.text(ui::RectF(20, 16, SIDE - 30, 32), L"\u2744 Desktop Snow", 17, gui.t.text, true);
    const wchar_t* tabs[] = { L"tab_snow", L"tab_look", L"tab_fun", L"tab_general" };
    for (int i = 0; i < 4; i++) {
        ui::RectF r(10, 66 + i * 44.0f, SIDE - 20.0f, 38);
        if (page == i) gui.box(r, 9, gui.t.accent);
        else if (gui.hover(r)) gui.box(r, 9, gui.t.line);
        gui.text(ui::RectF(r.X + 14, r.Y, r.Width - 18, r.Height), tr(tabs[i]), 14, page == i ? gui.t.accentText : gui.t.text, page == i);
        gui.click(r, [i] {
            page = i;
            capturingKeys = langOpen = false;
        });
    }
    gui.toggle(16, SET_H - 80.0f, SIDE - 26.0f, tr(L"snow_on"), cfg.on != 0, [] { toggleSnow(); });
    gui.link(ui::RectF(20, SET_H - 38.0f, 120, 24), L"by VoxelKat", L"https://github.com/VoxelKat");
    gui.text(ui::RectF(SIDE + 22.0f, 16, 400, 34), tr(tabs[page]), 20, gui.t.text, true);
    if (page == 0) snowPage();
    else if (page == 1) lookPage();
    else if (page == 2) funPage();
    else generalPage();
    if (langOpen && page == 3) languageList();
    if (askFile) fileDialog();
}

static void stopPicking() {
    picking = false;
    if (settingsWnd) InvalidateRect(settingsWnd, nullptr, FALSE);
}

// called while the user chooses a window with the mouse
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
    EnterCriticalSection(&frameLock);
    cfg.exclude.insert(name);
    LeaveCriticalSection(&frameLock);
    saveSettings();
}

static LRESULT CALLBACK SettingsProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (capturingKeys && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)) {
        if (wp == VK_CONTROL || wp == VK_SHIFT || wp == VK_MENU || wp == VK_LWIN || wp == VK_RWIN) return 0;
        BYTE flags = 0;
        if (GetKeyState(VK_SHIFT) & 0x8000) flags |= HOTKEYF_SHIFT;
        if (GetKeyState(VK_CONTROL) & 0x8000) flags |= HOTKEYF_CONTROL;
        if (GetKeyState(VK_MENU) & 0x8000) flags |= HOTKEYF_ALT;
        if (lp & (1 << 24)) flags |= HOTKEYF_EXT;
        if (wp == VK_BACK || wp == VK_DELETE) cfg.hotkey = 0;
        else if (flags & (HOTKEYF_CONTROL | HOTKEYF_ALT)) cfg.hotkey = MAKEWORD((BYTE)wp, flags);
        else if (wp != VK_ESCAPE) return 0;
        capturingKeys = false;
        saveSettings();
        if (!registerHotkey()) MessageBoxW(h, tr(L"hotkey_busy"), tr(L"tray"), MB_ICONWARNING);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_MOUSEWHEEL && langOpen) {
        langScroll += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_MOUSEWHEEL && page == 2) {
        listScroll += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_DESTROY) {
        picking = capturingKeys = langOpen = false;
        askFile = false;
        if (upState == UP_FILE_READY) setUpdate(UP_IDLE);
        settingsWnd = nullptr;
        gui.dragging = nullptr;
        return 0;
    }
    if (gui.hwnd == h) {
        gui.t = ui::theme(isDark());
        LRESULT result;
        if (gui.handle(msg, wp, lp, gui.t.back, paintSettings, result)) return result;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void openSettings() {
    if (settingsWnd) {
        ShowWindow(settingsWnd, SW_RESTORE);
        SetForegroundWindow(settingsWnd);
        return;
    }
    ui::startGdiplus();
    hsvFromColor(cfg.color);
    settingsWnd = ui::makeWindow(L"SnowSettings", tr(L"settings"), SettingsProc, SET_W, SET_H);
    if (!settingsWnd) return;
    gui.hwnd = settingsWnd;
    ui::darkTitle(settingsWnd, isDark());
    ShowWindow(settingsWnd, SW_SHOW);
    SetForegroundWindow(settingsWnd);
}

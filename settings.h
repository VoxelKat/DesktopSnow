#pragma once
// Settings are saved in the Windows registry
#include <windows.h>
#include <set>
#include <string>
#include "lang.h"

const int SNOW_WHITE = 0xE4F0FF;  // standard snow color, a little blue

struct Settings {
    // sliders, all in percent. 100 = default
    int amount = 100, speed = 100, size = 100, height = 100, wind = 100, uneven = 100, brush = 100, shake = 100;
    int icons = 1, taskbar = 1, balls = 1, rainbow = 0;
    int color = SNOW_WHITE; // snow color
    int autoUpdate = 1;  // look for new versions
    int northern = 1;    // northern lights on New Year's Eve
    int giftYear = 0, giftColor = 0;  // New Year gift: when it was opened and its colors
    int theme = 0;        // 0 auto, 1 light, 2 dark
    int on = 1;          // snow is on
    int hotkey = 0x0653; // Ctrl + Alt + S
    std::set<std::wstring> exclude;  // program names like "discord.exe"
};
static Settings cfg;
static unsigned shapeVersion = 1;  // changes when snow height settings change

struct Field { const wchar_t* name; int* value; int min, max; };
static const Field sliders[] = {
    { L"amount", &cfg.amount, 10, 300 }, { L"speed", &cfg.speed, 30, 300 }, { L"size", &cfg.size, 50, 220 },
    { L"height", &cfg.height, 20, 250 }, { L"wind", &cfg.wind, 0, 300 },   { L"uneven", &cfg.uneven, 0, 180 },
    { L"brush", &cfg.brush, 40, 250 },   { L"shake", &cfg.shake, 0, 300 },
};
static const Field checks[] = { { L"icons", &cfg.icons, 0, 1 }, { L"taskbar", &cfg.taskbar, 0, 1 }, { L"balls", &cfg.balls, 0, 1 },
                               { L"rainbow", &cfg.rainbow, 0, 1 },
                               { L"autoUpdate", &cfg.autoUpdate, 0, 1 }, { L"northern", &cfg.northern, 0, 1 } };
static const Field hidden[] = { { L"on", &cfg.on, 0, 1 }, { L"hotkey", &cfg.hotkey, 0, 0xFFFF },
                               { L"color", &cfg.color, 0, 0xFFFFFF }, { L"theme", &cfg.theme, 0, 2 },
                               { L"giftYear", &cfg.giftYear, 0, 9999 }, { L"giftColor", &cfg.giftColor, 0, 100000 } };

static void loadSettings() {
    auto read = [](const Field& f) {
        DWORD v = 0, size = sizeof(v);
        if (RegGetValueW(HKEY_CURRENT_USER, APP_KEY, f.name, RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS &&
            (int)v >= f.min && (int)v <= f.max) *f.value = (int)v;
    };
    for (const Field& f : sliders) read(f);
    for (const Field& f : checks) read(f);
    for (const Field& f : hidden) read(f);
    if (cfg.color == 0xFFFFFF) cfg.color = SNOW_WHITE;  // old pure white
    static wchar_t text[8192];
    DWORD size = sizeof(text);
    if (RegGetValueW(HKEY_CURRENT_USER, APP_KEY, L"Exclude", RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS) {
        std::wstring all = text;
        for (size_t a = 0; a < all.size();) {
            size_t b = all.find(L'|', a);
            if (b == std::wstring::npos) b = all.size();
            if (b > a) cfg.exclude.insert(all.substr(a, b - a));
            a = b + 1;
        }
    }
}

static void saveSettings() {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, APP_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    auto write = [k](const Field& f) {
        DWORD v = (DWORD)*f.value;
        RegSetValueExW(k, f.name, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
    };
    for (const Field& f : sliders) write(f);
    for (const Field& f : checks) write(f);
    for (const Field& f : hidden) write(f);
    std::wstring all;
    for (const std::wstring& e : cfg.exclude) all += e + L"|";
    RegSetValueExW(k, L"Exclude", 0, REG_SZ, (const BYTE*)all.c_str(), (DWORD)((all.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

// program name of a window, lower case
static std::wstring programName(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return L"";
    wchar_t path[1024] = L"";
    DWORD n = 1024;
    BOOL ok = QueryFullProcessImageNameW(p, 0, path, &n);
    CloseHandle(p);
    if (!ok) return L"";
    std::wstring s = path;
    s = s.substr(s.find_last_of(L'\\') + 1);
    CharLowerBuffW(&s[0], (DWORD)s.size());
    return s;
}

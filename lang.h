#pragma once
// Texts of the program. Every file lang\xx.txt is one language (xx = en, uk, pl...)
#include <windows.h>
#include <map>
#include <string>
#include <vector>

static const wchar_t* APP_KEY = L"Software\\DesktopSnow";
static std::map<std::wstring, std::wstring> texts;
static std::wstring chosenLang;  // empty = auto

static std::wstring exePath() {
    wchar_t p[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}
static std::wstring exeDir() {
    std::wstring p = exePath();
    return p.substr(0, p.find_last_of(L'\\') + 1);
}

// read one language file into the map
static bool readLang(const std::wstring& code, std::map<std::wstring, std::wstring>& out) {
    std::wstring path = exeDir() + L"lang\\" + code + L".txt";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::string data(65536, 0);
    DWORD got = 0;
    ReadFile(f, &data[0], (DWORD)data.size(), &got, nullptr);
    CloseHandle(f);
    std::wstring text(got, 0);
    int n = got ? MultiByteToWideChar(CP_UTF8, 0, data.data(), got, &text[0], got) : 0;
    text.resize(n);
    if (!text.empty() && text[0] == 0xFEFF) text.erase(0, 1);
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        size_t eq = line.find(L'=');
        if (eq != std::wstring::npos) out[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return true;
}

// English first, then the chosen language on top. So missing lines stay English
static void loadTexts() {
    std::wstring code = chosenLang;
    if (code.empty()) {
        wchar_t iso[16] = L"en";
        GetLocaleInfoW(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), LOCALE_SISO639LANGNAME, iso, 16);
        code = iso;
    }
    texts.clear();
    readLang(L"en", texts);
    if (code != L"en") readLang(code, texts);
}

static const wchar_t* tr(const wchar_t* key) {
    auto it = texts.find(key);
    return it != texts.end() ? it->second.c_str() : key;
}

static std::vector<std::wstring> langList() {
    std::vector<std::wstring> list;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((exeDir() + L"lang\\*.txt").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return list;
    do {
        std::wstring n = fd.cFileName;
        list.push_back(n.substr(0, n.find_last_of(L'.')));
    } while (FindNextFileW(h, &fd) && list.size() < 80);
    FindClose(h);
    return list;
}

static void loadLangChoice() {
    wchar_t v[32] = L"";
    DWORD size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, APP_KEY, L"Lang", RRF_RT_REG_SZ, nullptr, v, &size) == ERROR_SUCCESS) chosenLang = v;
    loadTexts();
}

static void setLang(const std::wstring& code) {
    chosenLang = code;
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, APP_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(k, L"Lang", 0, REG_SZ, (const BYTE*)code.c_str(), (DWORD)((code.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(k);
    }
    loadTexts();
}

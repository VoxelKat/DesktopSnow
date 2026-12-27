#pragma once
// Is this an official file? GitHub keeps a SHA-256 of every file in a release, we compare with it.
// Also: update from a file that the user chose. This file is included from main.cpp
#include <bcrypt.h>
#include <atomic>
#include <fstream>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "bcrypt.lib")
#endif

const UINT WM_FILE_READY = WM_APP + 4;  // wParam: 1 ok, 0 this is not Desktop Snow
const UINT WM_SELF_CHECKED = WM_APP + 5;

// the version is written inside the exe, so we can read it from a chosen file too
static const wchar_t* volatile versionMark = L"SNOWVERSION:" APP_VERSION L"|";

static std::atomic<int> selfTrust(-1);  // 1 official, 0 modified, -1 we do not know yet
static std::wstring chosenFile, fileVersion;
static int fileTrust = -1;

static std::vector<char> readFile(const std::wstring& path) {
    std::vector<char> data;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return data;
    DWORD size = GetFileSize(f, nullptr), got = 0;
    if (size && size < 50 * 1024 * 1024) {
        data.resize(size);
        if (!ReadFile(f, data.data(), size, &got, nullptr) || got != size) data.clear();
    }
    CloseHandle(f);
    return data;
}

static std::string sha256(std::vector<char>& data) {
    std::string out;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    unsigned char sum[32];
    if (!data.empty() && !BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) &&
        !BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) &&
        !BCryptHashData(hash, (PUCHAR)data.data(), (ULONG)data.size(), 0) && !BCryptFinishHash(hash, sum, 32, 0)) {
        for (unsigned char c : sum) {
            out += "0123456789abcdef"[c >> 4];
            out += "0123456789abcdef"[c & 15];
        }
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return out;
}

// returns 1 if some release has a file with this hash (tag = its version), 0 if none, -1 no internet
static int findRelease(const std::string& hex, std::wstring& tag) {
    std::string json;
    std::wstring path = std::wstring(L"/repos/") + GITHUB_REPO + L"/releases?per_page=100";
    if (hex.empty() || !httpsGet(L"api.github.com", path, &json, nullptr)) return -1;
    size_t at = json.find("sha256:" + hex);
    if (at == std::string::npos) return 0;
    size_t p = json.rfind("\"tag_name\"", at);
    if (p == std::string::npos) return 0;
    size_t a = json.find('"', json.find(':', p)), b = json.find('"', a + 1);
    if (b == std::string::npos) return 0;
    std::string t = json.substr(a + 1, b - a - 1);
    tag.assign(t.begin(), t.end());
    return 1;
}

static bool contains(const std::vector<char>& data, const std::wstring& text) {
    const char* t = (const char*)text.c_str();
    return std::search(data.begin(), data.end(), t, t + text.size() * sizeof(wchar_t)) != data.end();
}

static std::wstring versionInside(const std::vector<char>& data) {
    std::wstring mark = L"SNOWVERSION";
    mark += L':';
    const char* t = (const char*)mark.c_str();
    auto at = std::search(data.begin(), data.end(), t, t + mark.size() * sizeof(wchar_t));
    std::wstring v;
    if (at == data.end()) return v;  // old versions do not have it
    for (size_t i = (at - data.begin()) + mark.size() * sizeof(wchar_t); i + 1 < data.size() && v.size() < 20; i += 2) {
        wchar_t c = (wchar_t)((unsigned char)data[i] | ((unsigned char)data[i + 1] << 8));
        if (c == L'|') return v;
        v += c;
    }
    return L"";
}

static DWORD WINAPI selfThread(void*) {
    std::vector<char> me = readFile(exePath());
    std::string hex = sha256(me);
    std::wstring now(hex.begin(), hex.end()), tag;
    wchar_t saved[80] = L"";
    DWORD size = sizeof(saved);
    RegGetValueW(HKEY_CURRENT_USER, APP_KEY, L"Verified", RRF_RT_REG_SZ, nullptr, saved, &size);
    if (!now.empty() && now == saved) selfTrust = 1;  // checked before, works without internet
    else {
        int found = findRelease(hex, tag);
        if (found == 1 && tag == APP_VERSION) {
            selfTrust = 1;
            RegSetKeyValueW(HKEY_CURRENT_USER, APP_KEY, L"Verified", REG_SZ, now.c_str(), (DWORD)((now.size() + 1) * sizeof(wchar_t)));
        } else if (found >= 0) selfTrust = 0;
    }
    PostMessageW(updateWindow, WM_SELF_CHECKED, 0, 0);
    return 0;
}

// makes a temp folder with Snow.exe from the chosen zip or exe
static bool prepareFile(std::vector<char>& original) {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    updateDir = std::wstring(temp) + L"SnowUpdate" + std::to_wstring(GetTickCount64());
    if (!CreateDirectoryW(updateDir.c_str(), nullptr)) return false;
    original = readFile(chosenFile);
    if (original.size() < 2) return false;
    bool zip = original[0] == 'P' && original[1] == 'K';
    std::wstring copy = updateDir + (zip ? L"\\Snow.zip" : L"\\Snow.exe");
    if (!CopyFileW(chosenFile.c_str(), copy.c_str(), FALSE)) return false;
    original = readFile(copy);  // check the copy, so nobody can change it later
    return !zip || unpack(copy);
}

static DWORD WINAPI fileThread(void*) {
    std::vector<char> original;
    bool ok = prepareFile(original);
    if (ok) {
        std::vector<char> exe = readFile(updateDir + L"\\Snow.exe");
        ok = exe.size() > 2 && exe[0] == 'M' && exe[1] == 'Z' && contains(exe, L"DesktopSnowSingle");
        if (ok) {
            fileVersion = versionInside(exe);
            std::wstring tag;
            fileTrust = findRelease(sha256(original), tag);
            if (fileTrust == 1) fileVersion = tag;
        }
    }
    PostMessageW(updateWindow, WM_FILE_READY, ok, 0);
    return 0;
}

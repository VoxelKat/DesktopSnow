#pragma once
// Updates from GitHub Releases
#include <windows.h>
#include <winhttp.h>
#include <string>
#include "config.h"
#include "version.h"
#include "lang.h"

#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#endif

const UINT WM_CHECKED = WM_APP + 2;     // wParam: 0 error, 1 newest, 2 new version
const UINT WM_DOWNLOADED = WM_APP + 3;  // wParam: 1 ok, 0 error

static HWND updateWindow;
static std::wstring newTag, updateDir;

// download https address to memory (text) or to a file
static bool httpsGet(const wchar_t* host, const std::wstring& path, std::string* text, HANDLE file) {
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"DesktopSnow", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    DWORD status = 0, len = sizeof(status);
    if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr) &&
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr) &&
        status == 200) {
        char buf[16384];
        DWORD got = 0, written = 0;
        ok = true;
        while (ok) {
            if (!WinHttpReadData(r, buf, sizeof(buf), &got)) ok = false;
            else if (got == 0) break;
            else if (text) text->append(buf, got);
            else ok = WriteFile(file, buf, got, &written, nullptr) && written == got;
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

// "v1.2.10" -> one number, so we can compare versions
static unsigned long long versionNumber(const std::wstring& v) {
    unsigned long long parts[3] = { 0, 0, 0 };
    int i = 0;
    for (wchar_t ch : v) {
        if (ch >= L'0' && ch <= L'9') parts[i] = parts[i] * 10 + (ch - L'0');
        else if (ch == L'.' && ++i > 2) break;
    }
    return parts[0] * 1000000000000ULL + parts[1] * 1000000ULL + parts[2];
}

static DWORD WINAPI checkThread(void*) {
    std::string json;
    std::wstring path = std::wstring(L"/repos/") + GITHUB_REPO + L"/releases/latest";
    WPARAM result = 0;
    if (httpsGet(L"api.github.com", path, &json, nullptr)) {
        size_t p = json.find("\"tag_name\"");
        size_t a = p == std::string::npos ? p : json.find('"', json.find(':', p));
        size_t b = a == std::string::npos ? a : json.find('"', a + 1);
        if (b != std::string::npos) {
            std::string tag = json.substr(a + 1, b - a - 1);
            if (!tag.empty() && tag.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos) {
                newTag.assign(tag.begin(), tag.end());
                result = versionNumber(newTag) > versionNumber(APP_VERSION) ? 2 : 1;
            }
        }
    }
    PostMessageW(updateWindow, WM_CHECKED, result, 0);
    return 0;
}

// unpack a zip next to itself (tar.exe is part of Windows 10/11)
static bool unpack(const std::wstring& zip) {
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\tar.exe\" -xf \"" + zip + L"\" -C \"" + updateDir + L"\"";
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

// download Snow.zip and unpack it to a temp folder
static bool downloadAndUnpack(const std::wstring& path) {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    updateDir = std::wstring(temp) + L"SnowUpdate" + std::to_wstring(GetTickCount64());
    if (!CreateDirectoryW(updateDir.c_str(), nullptr)) return false;
    std::wstring zip = updateDir + L"\\Snow.zip";
    HANDLE f = CreateFileW(zip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = httpsGet(L"github.com", path, nullptr, f);
    CloseHandle(f);
    return ok && unpack(zip);
}

static DWORD WINAPI downloadThread(void*) {
    std::wstring path = std::wstring(L"/") + GITHUB_REPO + L"/releases/download/" + newTag + L"/Snow.zip";
    PostMessageW(updateWindow, WM_DOWNLOADED, downloadAndUnpack(path) ? 1 : 0, 0);
    return 0;
}

// Windows lets us rename a running exe, then we copy the new one to its place
static bool installUpdate() {
    std::wstring exe = exePath(), old = exe + L".old", fresh = updateDir + L"\\Snow.exe";
    if (GetFileAttributesW(fresh.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    if (!MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) return false;
    if (!CopyFileW(fresh.c_str(), exe.c_str(), FALSE)) {
        MoveFileExW(old.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);
        return false;
    }
    CreateDirectoryW((exeDir() + L"lang").c_str(), nullptr);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((updateDir + L"\\lang\\*.txt").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do CopyFileW((updateDir + L"\\lang\\" + fd.cFileName).c_str(), (exeDir() + L"lang\\" + fd.cFileName).c_str(), FALSE);
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return true;
}

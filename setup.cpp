// Installer: downloads the newest Snow from GitHub. "SnowSetup.exe /uninstall" removes it
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <string>
#include "update.h"

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
// new style of buttons and checkbox
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

static const wchar_t* UNINSTALL_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\DesktopSnow";

static bool ukrainian() { return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_UKRAINIAN; }
static int say(const wchar_t* uk, const wchar_t* en, UINT flags) {
    return MessageBoxW(nullptr, ukrainian() ? uk : en, L"Snow Setup", flags | MB_TOPMOST);
}

// install question with a checkbox for the desktop shortcut
static bool askInstall(bool& desktop) {
    typedef HRESULT(WINAPI* DialogFn)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);
    HMODULE lib = LoadLibraryW(L"comctl32.dll");
    DialogFn dialog = lib ? (DialogFn)(void*)GetProcAddress(lib, "TaskDialogIndirect") : nullptr;
    bool uk = ukrainian();
    TASKDIALOGCONFIG c = {};
    c.cbSize = sizeof(c);
    c.pszWindowTitle = L"Snow Setup";
    c.pszMainInstruction = uk ? L"Встановити Desktop Snow?" : L"Install Desktop Snow?";
    c.pszContent = uk ? L"Буде завантажена остання версія." : L"The newest version will be downloaded.";
    c.pszVerificationText = uk ? L"Створити ярлик на робочому столі" : L"Create a desktop shortcut";
    c.dwCommonButtons = TDCBF_YES_BUTTON | TDCBF_NO_BUTTON;
    c.dwFlags = TDF_VERIFICATION_FLAG_CHECKED | TDF_ALLOW_DIALOG_CANCELLATION;
    int button = 0;
    BOOL checked = TRUE;
    if (dialog && SUCCEEDED(dialog(&c, &button, nullptr, &checked))) {
        desktop = checked != FALSE;
        return button == IDYES;
    }
    // simple questions if the new dialog is not available
    if (say(L"Встановити Desktop Snow? Буде завантажена остання версія.",
            L"Install Desktop Snow? The newest version will be downloaded.", MB_YESNO | MB_ICONQUESTION) != IDYES) return false;
    desktop = say(L"Створити ярлик на робочому столі?", L"Create a desktop shortcut?", MB_YESNO | MB_ICONQUESTION) == IDYES;
    return true;
}

static std::wstring folder(int id) {
    wchar_t p[MAX_PATH] = L"";
    SHGetFolderPathW(nullptr, id, nullptr, 0, p);
    return p;
}

static void shortcut(const std::wstring& link, const std::wstring& target, const std::wstring& dir) {
    IShellLinkW* s = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&s))) return;
    s->SetPath(target.c_str());
    s->SetWorkingDirectory(dir.c_str());
    IPersistFile* f = nullptr;
    if (SUCCEEDED(s->QueryInterface(IID_IPersistFile, (void**)&f))) {
        f->Save(link.c_str(), TRUE);
        f->Release();
    }
    s->Release();
}

static void closeSnow() {
    HWND w = FindWindowW(L"SnowMain", nullptr);
    if (!w) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    PostMessageW(w, WM_CLOSE, 0, 0);
    if (p) {
        if (WaitForSingleObject(p, 3000) != WAIT_OBJECT_0) TerminateProcess(p, 0);  // old version
        WaitForSingleObject(p, 3000);
        CloseHandle(p);
    }
}

static void setText(HKEY k, const wchar_t* name, const std::wstring& v) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}

static bool install(const std::wstring& dir, bool desktop) {
    if (!downloadAndUnpack(std::wstring(L"/") + GITHUB_REPO + L"/releases/latest/download/Snow.zip")) return false;
    std::wstring fresh = updateDir + L"\\Snow.exe", exe = dir + L"\\Snow.exe";
    if (GetFileAttributesW(fresh.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    closeSnow();
    SHCreateDirectoryExW(nullptr, (dir + L"\\lang").c_str(), nullptr);
    if (!CopyFileW(fresh.c_str(), exe.c_str(), FALSE)) return false;

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((updateDir + L"\\lang\\*.txt").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do CopyFileW((updateDir + L"\\lang\\" + fd.cFileName).c_str(), (dir + L"\\lang\\" + fd.cFileName).c_str(), FALSE);
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    std::wstring uninstaller = dir + L"\\Uninstall.exe";
    CopyFileW(exePath().c_str(), uninstaller.c_str(), FALSE);
    shortcut(folder(CSIDL_PROGRAMS) + L"\\Snow.lnk", exe, dir);
    std::wstring link = folder(CSIDL_DESKTOPDIRECTORY) + L"\\Snow.lnk";
    if (desktop) shortcut(link, exe, dir);
    else DeleteFileW(link.c_str());  // remove the old one, if there was one

    HKEY k;  // so it is visible in Windows "Installed apps"
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        setText(k, L"DisplayName", L"Desktop Snow");
        setText(k, L"DisplayIcon", exe);
        setText(k, L"UninstallString", L"\"" + uninstaller + L"\" /uninstall");
        RegCloseKey(k);
    }
    ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
    return true;
}

static void uninstall(const std::wstring& dir) {
    if (say(L"Видалити Desktop Snow? Ваші файли мов також видаляться.",
            L"Remove Desktop Snow? Your language files will be removed too.", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    closeSnow();
    DeleteFileW((folder(CSIDL_PROGRAMS) + L"\\Snow.lnk").c_str());
    DeleteFileW((folder(CSIDL_DESKTOPDIRECTORY) + L"\\Snow.lnk").c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);
    RegDeleteKeyW(HKEY_CURRENT_USER, APP_KEY);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"DesktopSnow");

    // a running exe cannot delete itself, so cmd removes the folder a bit later
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\cmd.exe\" /c ping -n 3 127.0.0.1 >nul & rmdir /s /q \"" + dir + L"\"";
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, sys, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int) {
    CoInitialize(nullptr);
    std::wstring local = folder(CSIDL_LOCAL_APPDATA);
    if (local.empty()) return 1;
    std::wstring dir = local + L"\\Programs\\DesktopSnow";  // no admin rights needed

    bool desktop = true;
    if (std::wstring(args) == L"/uninstall") uninstall(dir);
    else if (askInstall(desktop) && !install(dir, desktop))
        say(L"Не вдалося встановити. Перевірте інтернет і спробуйте ще раз.",
            L"Install failed. Check the internet and try again.", MB_ICONWARNING);
    CoUninitialize();
    return 0;
}

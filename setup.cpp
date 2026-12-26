// Installer: downloads the newest Snow from GitHub. "Uninstall.exe /uninstall" removes it
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <string>
#include "gui.h"
#include "update.h"

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")
#endif

static const wchar_t* UNINSTALL_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\DesktopSnow";
static const wchar_t* RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const int W = 600, H = 420;
const UINT WM_DONE = WM_APP + 20;

static ui::Gui gui;
static HWND pathBox;
static HFONT pathFont;
static HBRUSH pathBrush;
static int page = 0;
static bool removing = false, failed = false;
static bool wantDesktop = false, wantStart = false, wantAuto = true, wantRun = true;
static std::wstring installDir;

static const wchar_t* T(const wchar_t* uk, const wchar_t* en) {
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_UKRAINIAN ? uk : en;
}

static std::wstring folder(int id) {
    wchar_t p[MAX_PATH] = L"";
    SHGetFolderPathW(nullptr, id, nullptr, 0, p);
    return p;
}
static std::wstring desktopLink() { return folder(CSIDL_DESKTOPDIRECTORY) + L"\\Snow.lnk"; }
static std::wstring startLink() { return folder(CSIDL_PROGRAMS) + L"\\Snow.lnk"; }
static bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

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
        if (WaitForSingleObject(p, 4000) != WAIT_OBJECT_0) TerminateProcess(p, 0);  // old version
        WaitForSingleObject(p, 3000);
        CloseHandle(p);
    }
}

static void setText(HKEY root, const wchar_t* key, const wchar_t* name, const std::wstring& v) {
    RegSetKeyValueW(root, key, name, REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}

// if the chosen folder has other files, we make our own folder inside it
static std::wstring safeFolder(std::wstring dir) {
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L' ')) dir.pop_back();
    if (dir.size() < 3 || dir[1] != L':') return dir.size() == 2 && dir[1] == L':' ? dir + L"\\DesktopSnow" : L"";
    if (exists(dir + L"\\Snow.exe")) return dir;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    bool empty = true;
    if (h != INVALID_HANDLE_VALUE) {
        do if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) empty = false;
        while (empty && FindNextFileW(h, &fd));
        FindClose(h);
    }
    return empty ? dir : dir + L"\\DesktopSnow";
}

static bool install(const std::wstring& dir) {
    if (dir.empty()) return false;
    if (!downloadAndUnpack(std::wstring(L"/") + GITHUB_REPO + L"/releases/latest/download/Snow.zip")) return false;
    std::wstring fresh = updateDir + L"\\Snow.exe", exe = dir + L"\\Snow.exe";
    if (!exists(fresh)) return false;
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
    if (wantDesktop) shortcut(desktopLink(), exe, dir);
    else DeleteFileW(desktopLink().c_str());
    if (wantStart) shortcut(startLink(), exe, dir);
    else DeleteFileW(startLink().c_str());
    if (wantAuto) setText(HKEY_CURRENT_USER, RUN, L"DesktopSnow", L"\"" + exe + L"\"");
    else RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, L"DesktopSnow");

    // so it is visible in Windows "Installed apps"
    setText(HKEY_CURRENT_USER, UNINSTALL_KEY, L"DisplayName", L"Desktop Snow");
    setText(HKEY_CURRENT_USER, UNINSTALL_KEY, L"Publisher", L"VoxelKat");
    setText(HKEY_CURRENT_USER, UNINSTALL_KEY, L"DisplayIcon", exe);
    setText(HKEY_CURRENT_USER, UNINSTALL_KEY, L"InstallLocation", dir);
    setText(HKEY_CURRENT_USER, UNINSTALL_KEY, L"UninstallString", L"\"" + uninstaller + L"\" /uninstall");
    return true;
}

// removes only our own files, never the whole folder
static void uninstall() {
    std::wstring dir = exeDir();
    dir.pop_back();
    closeSnow();
    DeleteFileW(startLink().c_str());
    DeleteFileW(desktopLink().c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);
    RegDeleteKeyW(HKEY_CURRENT_USER, APP_KEY);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, L"DesktopSnow");
    DeleteFileW((dir + L"\\Snow.exe").c_str());
    DeleteFileW((dir + L"\\Snow.exe.old").c_str());
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\lang\\*.txt").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do DeleteFileW((dir + L"\\lang\\" + fd.cFileName).c_str());
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW((dir + L"\\lang").c_str());
}

// a running exe cannot delete itself, so cmd does it after we close
static void removeSelf() {
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring dir = exeDir();
    dir.pop_back();
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\cmd.exe\" /c ping -n 3 127.0.0.1 >nul & del /q \"" + exePath() +
                       L"\" & rmdir \"" + dir + L"\"";
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, sys, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

static DWORD WINAPI workThread(void* window) {
    CoInitialize(nullptr);
    bool ok = true;
    if (removing) uninstall();
    else ok = install(installDir);
    CoUninitialize();
    PostMessageW((HWND)window, WM_DONE, ok, 0);
    return 0;
}

static void start() {
    page = removing ? 1 : 2;
    failed = false;
    ShowWindow(pathBox, SW_HIDE);
    CloseHandle(CreateThread(nullptr, 0, workThread, gui.hwnd, 0, nullptr));
}

static void browse() {
    IFileDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return;
    DWORD opt = 0;
    d->GetOptions(&opt);
    d->SetOptions(opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    IShellItem* item = nullptr;
    if (SUCCEEDED(d->Show(gui.hwnd)) && SUCCEEDED(d->GetResult(&item))) {
        wchar_t* path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            std::wstring p = path;
            if (p.size() < 4 || p.substr(p.find_last_of(L'\\') + 1) != L"DesktopSnow")
                p += (p.back() == L'\\' ? L"" : L"\\") + std::wstring(L"DesktopSnow");
            SetWindowTextW(pathBox, p.c_str());
            CoTaskMemFree(path);
        }
        item->Release();
    }
    d->Release();
}

static void title(const wchar_t* big, const wchar_t* note) {
    gui.text(ui::RectF(40, 30, W - 80.0f, 40), big, 24, gui.t.text, true);
    gui.text(ui::RectF(40, 76, W - 80.0f, 50), note, 14, gui.t.soft, false, 0, true);
}

static void bottom() {
    Gdiplus::Pen line(gui.t.line);
    gui.g->DrawLine(&line, 0, H - 72, W, H - 72);
    gui.link(ui::RectF(24, H - 48.0f, 110, 24), L"by VoxelKat", L"https://github.com/VoxelKat");
}

static void paint() {
    float by = H - 54.0f;
    ui::RectF right(W - 164.0f, by, 140, 36), left(W - 314.0f, by, 140, 36);
    bottom();
    if (removing) {
        if (page == 0) {
            title(T(L"Видалити Desktop Snow?", L"Remove Desktop Snow?"),
                  T(L"Сніг, ярлики, налаштування та файли перекладів буде видалено.",
                    L"The snow, shortcuts, settings and language files will be removed."));
            gui.button(left, T(L"Ні", L"No"), false, [] { DestroyWindow(gui.hwnd); });
            gui.button(right, T(L"Так", L"Yes"), true, [] { start(); });
        } else if (page == 1) {
            title(T(L"Видалення…", L"Removing…"), L"");
        } else {
            title(T(L"Видалення завершено", L"Removed"),
                  T(L"Дякуємо, що користувались. Гарної зими!", L"Thank you for using it. Have a nice winter!"));
            gui.button(right, T(L"Дякую", L"Thanks"), true, [] { DestroyWindow(gui.hwnd); });
        }
        return;
    }
    if (page == 0) {
        gui.text(ui::RectF(0, 40, W, 90), L"\u2744", 72, gui.t.accent, false, 1);
        gui.text(ui::RectF(0, 134, W, 40), L"Desktop Snow", 28, gui.t.text, true, 1);
        gui.text(ui::RectF(70, 186, W - 140.0f, 100),
                 T(L"Справжня зима на вашому робочому столі: сніг лягає на вікна та значки, з нього можна ліпити сніжки, "
                   L"а дехто навіть бачив сніговика.",
                   L"Real winter on your desktop: snow lies on windows and icons, you can make snowballs, "
                   L"and some people have even seen a snowman."),
                 15, gui.t.soft, false, 1, true);
        gui.button(right, T(L"Далі", L"Next"), true, [] {
            page = 1;
            ShowWindow(pathBox, SW_SHOW);
        });
    } else if (page == 1) {
        title(T(L"Куди встановити?", L"Where to install?"), T(L"Права адміністратора не потрібні.", L"Admin rights are not needed."));
        ui::RectF field(40, 126, W - 190.0f, 36);
        gui.box(field, 8, gui.t.card);
        gui.frame(field, 8, gui.t.line);
        gui.button(ui::RectF(W - 140.0f, 126, 100, 36), T(L"Огляд…", L"Browse…"), false, [] { browse(); });
        gui.check(40, 186, 460, T(L"Створити ярлик на робочому столі", L"Create a desktop shortcut"), wantDesktop, [] { wantDesktop = !wantDesktop; });
        gui.check(40, 222, 460, T(L"Створити ярлик у меню «Пуск»", L"Create a Start menu shortcut"), wantStart, [] { wantStart = !wantStart; });
        gui.check(40, 258, 460, T(L"Запускати разом із Windows", L"Start with Windows"), wantAuto, [] { wantAuto = !wantAuto; });
        gui.button(left, T(L"Назад", L"Back"), false, [] {
            page = 0;
            ShowWindow(pathBox, SW_HIDE);
        });
        gui.button(right, T(L"Завантажити", L"Download"), true, [] {
            wchar_t text[1024] = L"";
            GetWindowTextW(pathBox, text, 1024);
            installDir = safeFolder(text);
            if (installDir.empty()) MessageBoxW(gui.hwnd, T(L"Вкажіть повний шлях, наприклад D:\\Games\\DesktopSnow", L"Write a full path, for example D:\\Games\\DesktopSnow"), L"Desktop Snow", MB_ICONWARNING);
            else start();
        });
    } else if (page == 2) {
        title(T(L"Завантаження…", L"Downloading…"), T(L"Це займе кілька секунд.", L"This takes a few seconds."));
    } else if (failed) {
        title(T(L"Не вдалося встановити", L"Install failed"),
              T(L"Перевірте інтернет і чи можна записувати в обрану папку.", L"Check the internet and that you can write to the folder."));
        gui.button(right, T(L"Назад", L"Back"), true, [] {
            page = 1;
            ShowWindow(pathBox, SW_SHOW);
        });
    } else {
        title(T(L"Встановлення завершене", L"Installation complete"), installDir.c_str());
        gui.check(40, 160, 460, T(L"Увімкнути після завершення", L"Start the snow now"), wantRun, [] { wantRun = !wantRun; });
        gui.button(right, T(L"Завершити", L"Finish"), true, [] {
            if (wantRun) ShellExecuteW(nullptr, L"open", (installDir + L"\\Snow.exe").c_str(), nullptr, installDir.c_str(), SW_SHOWNORMAL);
            DestroyWindow(gui.hwnd);
        });
    }
}

static LRESULT CALLBACK SetupProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DONE) {
        failed = !wp;
        page = removing ? 2 : 3;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_CLOSE && page == (removing ? 1 : 2)) return 0;  // wait until work is done
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (msg == WM_CTLCOLOREDIT) {
        SetTextColor((HDC)wp, gui.t.text.ToCOLORREF());
        SetBkColor((HDC)wp, gui.t.card.ToCOLORREF());
        return (LRESULT)pathBrush;
    }
    if (gui.hwnd == h) {
        LRESULT result;
        if (gui.handle(msg, wp, lp, gui.t.back, paint, result)) return result;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitialize(nullptr);
    ui::startGdiplus();
    removing = std::wstring(args) == L"/uninstall";
    // only the installed Uninstall.exe may remove files near it
    std::wstring me = exePath();
    if (removing && _wcsicmp(me.substr(me.find_last_of(L'\\') + 1).c_str(), L"Uninstall.exe") != 0) return 1;

    wchar_t old[MAX_PATH] = L"";
    DWORD size = sizeof(old);
    if (RegGetValueW(HKEY_CURRENT_USER, UNINSTALL_KEY, L"InstallLocation", RRF_RT_REG_SZ, nullptr, old, &size) == ERROR_SUCCESS && old[0])
        installDir = old;  // installed before
    else installDir = folder(CSIDL_LOCAL_APPDATA) + L"\\Programs\\DesktopSnow";

    bool dark = ui::windowsIsDark();
    gui.t = ui::theme(dark);
    HWND h = ui::makeWindow(L"SnowSetupWindow", removing ? T(L"Видалення Desktop Snow", L"Remove Desktop Snow") : T(L"Встановлення Desktop Snow", L"Install Desktop Snow"),
                            SetupProc, W, H);
    if (!h) return 1;
    gui.hwnd = h;
    ui::darkTitle(h, dark);
    float k = ui::scaleOf(h);
    pathBrush = CreateSolidBrush(gui.t.card.ToCOLORREF());
    pathFont = CreateFontW(-(int)(14 * k), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    pathBox = CreateWindowExW(0, L"EDIT", installDir.c_str(), WS_CHILD | ES_AUTOHSCROLL, (int)(50 * k), (int)(134 * k),
                              (int)((W - 210) * k), (int)(21 * k), h, nullptr, inst, nullptr);
    SendMessageW(pathBox, WM_SETFONT, (WPARAM)pathFont, TRUE);
    ShowWindow(h, SW_SHOW);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (removing && page == 2) removeSelf();
    CoUninitialize();
    return 0;
}

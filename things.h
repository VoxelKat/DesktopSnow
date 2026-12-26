#pragma once
// Finds desktop icons, so snow can lie on them.
// It works in its own thread because Windows answers slowly sometimes.
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <servprov.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <map>
#include <string>
#include <vector>
#include "settings.h"

#ifdef _MSC_VER
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "uuid.lib")
#endif

struct Thing {
    unsigned long long key;
    float left, top, width, maxScale;
    std::vector<float> dy;   // shape of the top side, one value for every 4 pixels
    std::vector<char> solid; // 0 = nothing to lie on
};

static CRITICAL_SECTION thingsLock;
static std::vector<Thing> foundThings;

static float dpiScale(HWND h) {
    UINT d = GetDpiForWindow(h);
    return d ? d / 96.0f : 1.0f;
}

static unsigned long long makeKey(const std::wstring& s, long x, long y) {
    unsigned long long k = 1469598103934665603ULL;
    for (wchar_t c : s) k = (k ^ c) * 1099511628211ULL;
    k = (k ^ (unsigned)x) * 1099511628211ULL;
    return (k ^ (unsigned)y) * 1099511628211ULL;
}

// look at the icon picture and find where it starts from the top
static void iconShape(IShellItemImageFactory* factory, int px, Thing& t) {
    int cells = px / 4;
    t.dy.assign(cells, 0);
    t.solid.assign(cells, 1);
    SIZE size = { px, px };
    HBITMAP bmp = nullptr;
    if (FAILED(factory->GetImage(size, SIIGBF_RESIZETOFIT, &bmp)) || !bmp) return;
    BITMAP info = {};
    GetObjectW(bmp, sizeof(info), &info);
    int w = info.bmWidth, h = info.bmHeight < 0 ? -info.bmHeight : info.bmHeight;
    if (w > 0 && h > 0 && w <= 1024 && h <= 1024) {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        std::vector<DWORD> pix((size_t)w * h);
        HDC dc = GetDC(nullptr);
        int got = GetDIBits(dc, bmp, 0, h, pix.data(), &bi, DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
        bool alpha = false;
        for (DWORD p : pix) if (p >> 24) { alpha = true; break; }
        if (got && alpha) {
            int ox = (px - w) / 2, oy = (px - h) / 2;
            for (int i = 0; i < cells; i++) {
                int x = i * 4 + 2 - ox, y = 0;
                if (x >= 0 && x < w)
                    while (y < h && (pix[(size_t)y * w + x] >> 24) < 100) y++;
                else y = h;
                t.solid[i] = y < h;
                t.dy[i] = (float)(y + oy);
            }
        }
    }
    DeleteObject(bmp);
}

static void findIcons(std::vector<Thing>& out, std::map<unsigned long long, Thing>& cache) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows)))) return;
    VARIANT where, empty;
    VariantInit(&where);
    VariantInit(&empty);
    where.vt = VT_I4;
    where.lVal = CSIDL_DESKTOP;
    long hwndLong = 0;
    ComPtr<IDispatch> disp;
    if (windows->FindWindowSW(&where, &empty, SWC_DESKTOP, &hwndLong, SWFO_NEEDDISPATCH, &disp) != S_OK || !disp) return;
    ComPtr<IServiceProvider> sp;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IFolderView2> folderView;
    ComPtr<IShellFolder> folder;
    if (FAILED(disp.As(&sp)) || FAILED(sp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
        FAILED(browser->QueryActiveShellView(&view)) || FAILED(view.As(&folderView)) ||
        FAILED(folderView->GetFolder(IID_PPV_ARGS(&folder)))) return;
    HWND defView = nullptr;
    view->GetWindow(&defView);
    HWND list = FindWindowExW(defView, nullptr, L"SysListView32", nullptr);
    if (!list || !IsWindowVisible(list)) return;  // icons are hidden

    FOLDERVIEWMODE mode;
    int iconSize = 48, count = 0;
    folderView->GetViewModeAndIconSize(&mode, &iconSize);
    int px = (int)(iconSize * dpiScale(list));
    folderView->ItemCount(SVGIO_ALLVIEW, &count);
    for (int i = 0; i < count && i < 300; i++) {
        PITEMID_CHILD pidl = nullptr;
        if (FAILED(folderView->Item(i, &pidl))) continue;
        POINT pt;
        if (SUCCEEDED(folderView->GetItemPosition(pidl, &pt))) {
            ClientToScreen(list, &pt);
            STRRET name;
            wchar_t text[300] = L"";
            if (SUCCEEDED(folder->GetDisplayNameOf(pidl, SHGDN_FORPARSING, &name)))
                StrRetToBufW(&name, pidl, text, 300);
            unsigned long long shapeKey = makeKey(text, px, 0);
            auto it = cache.find(shapeKey);
            if (it == cache.end()) {
                Thing shape = {};
                ComPtr<IShellItemImageFactory> factory;
                if (SUCCEEDED(SHCreateItemFromParsingName(text, nullptr, IID_PPV_ARGS(&factory))))
                    iconShape(factory.Get(), px, shape);
                it = cache.emplace(shapeKey, shape).first;
            }
            Thing t = it->second;
            t.key = makeKey(text, pt.x, pt.y);
            t.left = (float)pt.x;
            t.top = (float)pt.y;
            t.width = (float)px;
            t.maxScale = 0.45f;
            if (!t.dy.empty()) out.push_back(t);
        }
        CoTaskMemFree(pidl);
    }
}

// Snow on program buttons of the taskbar. Icons near the clock are skipped
static void findTaskbar(IUIAutomation* ui, std::vector<Thing>& out) {
    using Microsoft::WRL::ComPtr;
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_I4;
    v.lVal = UIA_ButtonControlTypeId;
    ComPtr<IUIAutomationCondition> isButton;
    if (FAILED(ui->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &isButton))) return;
    const wchar_t* classes[] = { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd" };
    for (const wchar_t* cls : classes) {
        for (HWND bar = FindWindowExW(nullptr, nullptr, cls, nullptr); bar; bar = FindWindowExW(nullptr, bar, cls, nullptr)) {
            ComPtr<IUIAutomationElement> root;
            ComPtr<IUIAutomationElementArray> list;
            if (FAILED(ui->ElementFromHandle(bar, &root)) || !root) continue;
            if (FAILED(root->FindAll(TreeScope_Descendants, isButton.Get(), &list)) || !list) continue;
            float k = dpiScale(bar);
            RECT barRect = {}, tray = {};
            GetWindowRect(bar, &barRect);
            HWND notify = FindWindowExW(bar, nullptr, L"TrayNotifyWnd", nullptr);
            long clockStart = notify && GetWindowRect(notify, &tray) ? tray.left : barRect.right - (long)(230 * k);
            int n = 0;
            list->get_Length(&n);
            for (int i = 0; i < n && i < 100; i++) {
                ComPtr<IUIAutomationElement> e;
                RECT r;
                if (FAILED(list->GetElement(i, &e)) || FAILED(e->get_CurrentBoundingRectangle(&r))) continue;
                float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
                if (w < 34 * k || w > 250 * k || h < 30 * k) continue;
                if ((r.left + r.right) / 2 >= clockStart) continue;  // internet, sound, clock...
                Thing t = {};
                t.width = 28 * k;
                t.left = (r.left + r.right) / 2.0f - t.width / 2;
                t.top = (r.top + r.bottom) / 2.0f - 13 * k;  // top of the icon inside the button
                t.maxScale = 0.28f;
                int cells = (int)(t.width / 4);
                for (int c = 0; c < cells; c++) {
                    float d = (c + 0.5f) / cells * 2 - 1;
                    t.dy.push_back(d * d * 3 * k);  // a bit round
                    t.solid.push_back(1);
                }
                t.key = makeKey(L"taskbar", (long)t.left, (long)t.top);
                out.push_back(t);
            }
        }
    }
}

static DWORD WINAPI thingsThread(void*) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::map<unsigned long long, Thing> cache;
    Microsoft::WRL::ComPtr<IUIAutomation> ui;
    CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ui));
    for (;;) {
        std::vector<Thing> now;
        if (cfg.icons) findIcons(now, cache);
        if (cfg.taskbar && ui) findTaskbar(ui.Get(), now);
        EnterCriticalSection(&thingsLock);
        foundThings.swap(now);
        LeaveCriticalSection(&thingsLock);
        Sleep(2000);
    }
}

static void startThings() {
    InitializeCriticalSection(&thingsLock);
    CloseHandle(CreateThread(nullptr, 0, thingsThread, nullptr, 0, nullptr));
}

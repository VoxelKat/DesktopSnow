#pragma once
// Our own buttons, switches and sliders. Used by the settings window and the installer
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>
#include <functional>
#include <string>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace ui {

using Gdiplus::Color;
using Gdiplus::RectF;

struct Theme { Color back, side, card, text, soft, line, accent, accentText, off; };

static Theme theme(bool dark) {
    if (dark)
        return { Color(255, 24, 27, 34), Color(255, 18, 21, 27), Color(255, 35, 39, 49), Color(255, 238, 242, 250),
                 Color(255, 150, 160, 178), Color(255, 54, 60, 74), Color(255, 74, 158, 255), Color(255, 255, 255, 255),
                 Color(255, 74, 81, 97) };
    return { Color(255, 243, 246, 251), Color(255, 232, 238, 248), Color(255, 255, 255, 255), Color(255, 28, 34, 48),
             Color(255, 100, 110, 130), Color(255, 216, 224, 238), Color(255, 38, 118, 232), Color(255, 255, 255, 255),
             Color(255, 190, 198, 212) };
}

static bool windowsIsDark() {
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

static float scaleOf(HWND h) {
    UINT d = GetDpiForWindow(h);
    return d ? d / 96.0f : 1.0f;
}

static void roundPath(Gdiplus::GraphicsPath& p, RectF r, float radius) {
    float d = min(radius * 2, min(r.Width, r.Height));
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}

typedef std::function<void(float, float, bool)> Action;  // x, y, first click

struct Gui {
    HWND hwnd = nullptr;
    Theme t;
    Gdiplus::Graphics* g = nullptr;
    float mx = -1, my = -1;
    struct Region { RectF r; Action fn; bool drag; std::function<void()> done; };
    std::vector<Region> regions;
    Action dragging;
    std::function<void()> dragDone;

    void redraw() { InvalidateRect(hwnd, nullptr, FALSE); }
    bool hover(RectF r) const { return r.Contains(mx, my) != 0; }
    void region(RectF r, Action fn, bool drag = false, std::function<void()> done = nullptr) {
        regions.push_back({ r, fn, drag, done });
    }
    void click(RectF r, std::function<void()> fn) { region(r, [fn](float, float, bool) { fn(); }); }

    void box(RectF r, float radius, Color fill) {
        Gdiplus::GraphicsPath p;
        roundPath(p, r, radius);
        Gdiplus::SolidBrush b(fill);
        g->FillPath(&b, &p);
    }
    void frame(RectF r, float radius, Color color, float width = 1) {
        Gdiplus::GraphicsPath p;
        roundPath(p, r, radius);
        Gdiplus::Pen pen(color, width);
        g->DrawPath(&pen, &p);
    }
    // align: 0 left, 1 center, 2 right
    void text(RectF r, const std::wstring& s, float size, Color color, bool bold = false, int align = 0, bool wrap = false) {
        Gdiplus::FontFamily family(L"Segoe UI");
        Gdiplus::Font font(&family, size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat f;
        f.SetAlignment(align == 1 ? Gdiplus::StringAlignmentCenter : align == 2 ? Gdiplus::StringAlignmentFar : Gdiplus::StringAlignmentNear);
        f.SetLineAlignment(wrap ? Gdiplus::StringAlignmentNear : Gdiplus::StringAlignmentCenter);
        f.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        if (!wrap) f.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::SolidBrush b(color);
        g->DrawString(s.c_str(), -1, &font, r, &f, &b);
    }
    void button(RectF r, const std::wstring& label, bool primary, std::function<void()> fn) {
        bool over = hover(r);
        Color fill = primary ? t.accent : t.card;
        box(r, 8, fill);
        if (!primary) frame(r, 8, over ? t.accent : t.line, 1.2f);
        if (over) box(r, 8, Color(primary ? 35 : 18, 255, 255, 255));
        text(r, label, 14, primary ? t.accentText : t.text, primary, 1);
        click(r, fn);
    }
    // on/off switch with text on the left
    void toggle(float x, float y, float w, const std::wstring& label, bool on, std::function<void()> fn) {
        text(RectF(x, y, w - 54, 28), label, 14, t.text);
        RectF s(x + w - 42, y + 4, 42, 22);
        box(s, 11, on ? t.accent : t.off);
        box(RectF(s.X + (on ? 23.0f : 3.0f), s.Y + 3, 16, 16), 8, Color(255, 255, 255, 255));
        click(RectF(x, y, w, 30), fn);
    }
    void check(float x, float y, float w, const std::wstring& label, bool on, std::function<void()> fn) {
        RectF b(x, y + 5, 20, 20);
        box(b, 5, on ? t.accent : t.card);
        frame(b, 5, on ? t.accent : t.off, 1.5f);
        if (on) {
            Gdiplus::Pen pen(Color(255, 255, 255, 255), 2.4f);
            Gdiplus::PointF p[3] = { { x + 4.5f, y + 15 }, { x + 8.5f, y + 19 }, { x + 15.5f, y + 11 } };
            g->DrawLines(&pen, p, 3);
        }
        text(RectF(x + 30, y, w - 30, 30), label, 14, t.text);
        click(RectF(x, y, w, 30), fn);
    }
    void slider(float x, float y, float w, int value, int lo, int hi, std::function<void(int)> set, std::function<void()> done) {
        float k = (value - lo) / (float)(hi - lo);
        box(RectF(x, y + 11, w, 6), 3, t.off);
        box(RectF(x, y + 11, max(6.0f, w * k), 6), 3, t.accent);
        RectF knob(x + w * k - 9, y + 5, 18, 18);
        box(knob, 9, Color(255, 255, 255, 255));
        frame(knob, 9, t.accent, 2.5f);
        region(RectF(x - 10, y, w + 20, 28), [=](float px, float, bool) {
            float v = max(0.0f, min(1.0f, (px - x) / w));
            set(lo + (int)(v * (hi - lo) + 0.5f));
        }, true, done);
    }
    void link(RectF r, const std::wstring& label, const wchar_t* url) {
        text(r, label, 13, hover(r) ? t.accent : t.soft);
        std::wstring u = url;
        click(r, [u] { ShellExecuteW(nullptr, L"open", u.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
    }

    // returns true if the message was handled. paint draws the whole window
    bool handle(UINT msg, WPARAM wp, LPARAM lp, Color back, const std::function<void()>& paint, LRESULT& result) {
        result = 0;
        float k = scaleOf(hwnd);
        if (msg == WM_ERASEBKGND) { result = 1; return true; }
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (rc.right > 0 && rc.bottom > 0) {
                Gdiplus::Bitmap buffer(rc.right, rc.bottom, PixelFormat32bppPARGB);
                Gdiplus::Graphics gr(&buffer);
                gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                gr.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                gr.Clear(back);
                gr.ScaleTransform(k, k);
                g = &gr;
                regions.clear();
                paint();
                g = nullptr;
                Gdiplus::Graphics screen(dc);
                screen.DrawImage(&buffer, 0, 0, rc.right, rc.bottom);
            }
            EndPaint(hwnd, &ps);
            return true;
        }
        if (msg == WM_MOUSEMOVE) {
            mx = GET_X_LPARAM(lp) / k;
            my = GET_Y_LPARAM(lp) / k;
            if (dragging) dragging(mx, my, false);
            TRACKMOUSEEVENT tm = { sizeof(tm), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tm);
            redraw();
            return true;
        }
        if (msg == WM_MOUSELEAVE) { mx = my = -1; redraw(); return true; }
        if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) {
            bool hand = false;
            for (const Region& r : regions) if (r.r.Contains(mx, my)) hand = true;
            SetCursor(LoadCursorW(nullptr, (LPCWSTR)(hand ? IDC_HAND : IDC_ARROW)));
            result = 1;
            return true;
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
            float x = GET_X_LPARAM(lp) / k, y = GET_Y_LPARAM(lp) / k;
            SetFocus(hwnd);
            for (size_t i = regions.size(); i-- > 0;) {
                if (!regions[i].r.Contains(x, y)) continue;
                Region r = regions[i];  // copy: the click can repaint the window
                if (r.drag) {
                    dragging = r.fn;
                    dragDone = r.done;
                    SetCapture(hwnd);
                }
                r.fn(x, y, true);
                redraw();
                break;
            }
            return true;
        }
        if (msg == WM_LBUTTONUP && dragging) {
            dragging = nullptr;
            ReleaseCapture();
            if (dragDone) dragDone();
            redraw();
            return true;
        }
        if (msg == WM_DPICHANGED) {
            RECT* r = (RECT*)lp;
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            redraw();
            return true;
        }
        return false;
    }
};

static void startGdiplus() {
    static ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput in;
    if (!token) Gdiplus::GdiplusStartup(&token, &in, nullptr);
}

static void darkTitle(HWND h, bool dark) {
    BOOL d = dark;
    DwmSetWindowAttribute(h, 20, &d, sizeof(d));
}

// window with a fixed inside size, in the middle of the screen
static HWND makeWindow(const wchar_t* cls, const wchar_t* title, WNDPROC proc, int width, int height) {
    static std::vector<std::wstring> done;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    HICON icon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    if (std::find(done.begin(), done.end(), cls) == done.end()) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = proc;
        wc.hInstance = inst;
        wc.lpszClassName = cls;
        wc.hIcon = icon;
        wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
        RegisterClassW(&wc);
        done.push_back(cls);
    }
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    HWND h = CreateWindowExW(0, cls, title, style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr, inst, nullptr);
    if (!h) return h;
    float k = scaleOf(h);
    RECT r = { 0, 0, (LONG)(width * k), (LONG)(height * k) }, work;
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetDpiForWindow(h));
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int w = r.right - r.left, hh = r.bottom - r.top;
    SetWindowPos(h, nullptr, work.left + (work.right - work.left - w) / 2, work.top + max(0L, (work.bottom - work.top - hh) / 2), w, hh, SWP_NOZORDER);
    return h;
}

}  // namespace ui

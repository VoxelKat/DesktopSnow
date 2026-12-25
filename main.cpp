// Snow on the desktop. Windows 10/11, C++ with Direct2D
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "config.h"
#include "lang.h"
#include "update.h"

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dxguid.lib")
#endif

using Microsoft::WRL::ComPtr;

static float rnd(float a, float b) { return a + (b - a) * (rand() / (float)RAND_MAX); }

// windows
struct Win {
    HWND hwnd;
    RECT rc;
    HMONITOR mon;
    bool full;  // window is full screen
};

static BOOL CALLBACK EnumProc(HWND h, LPARAM param) {
    auto& list = *reinterpret_cast<std::vector<Win>*>(param);
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId()) return TRUE;
    int cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return TRUE;  // skip overlays
    if (GetWindowTextLengthW(h) == 0) return TRUE;
    wchar_t cls[64] = L"";
    GetClassNameW(h, cls, 64);
    std::wstring c = cls;
    if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" || c == L"Shell_SecondaryTrayWnd") return TRUE;

    Win w;
    w.hwnd = h;
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &w.rc, sizeof(w.rc)))) GetWindowRect(h, &w.rc);
    if (w.rc.right - w.rc.left < 120 || w.rc.bottom - w.rc.top < 60) return TRUE;
    w.mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(w.mon, &mi);
    w.full = IsZoomed(h) || (w.rc.left <= mi.rcMonitor.left && w.rc.top <= mi.rcMonitor.top &&
                             w.rc.right >= mi.rcMonitor.right && w.rc.bottom >= mi.rcMonitor.bottom);
    list.push_back(w);
    return TRUE;
}

// snow
const float CELL = 4.0f;

struct Flake {
    float x, y, vx, vy, r, phase;
    bool loose;  // snow that was shaken off, it falls fast and does not stick
};

// random numbers that change smoothly, so snow has different height
static float noise(float x, unsigned seed) {
    int i = (int)std::floor(x);
    float t = x - i;
    auto hash = [seed](int n) {
        unsigned v = (unsigned)n * 374761393u + seed * 668265263u;
        v = (v ^ (v >> 13)) * 1274126177u;
        return (v & 0xffff) / 65535.0f;
    };
    t = t * t * (3 - 2 * t);
    return hash(i) + (hash(i + 1) - hash(i)) * t;
}

// flat place where snow can lie
struct Surface {
    float left = 0, top = 0, width = 0;
    std::vector<float> h, limit;
    std::vector<char> open;  // false if other window covers this part
    unsigned seed = (unsigned)rand();
    bool alive = false, placed = false, ground = false;

    void place(float l, float t, float w) {
        left = l; top = t;
        size_t n = (size_t)std::max(2.0f, w / CELL + 1);
        if (n == h.size() && w == width) return;
        width = w;
        h.resize(n, 0.0f);
        open.resize(n, 0);
        limit.resize(n);
        for (size_t i = 0; i < n; i++) {
            float x = i * CELL;
            float wave = (noise(x / 90.0f, seed) - 0.5f) * 1.5f + (noise(x / 26.0f, seed + 7) - 0.5f) * 0.6f;
            float edge = ground ? 1.0f : std::min(1.0f, std::sqrt(std::max(0.0f, std::min(x, w - x)) / 24.0f));
            limit[i] = SNOW_MAX_HEIGHT * std::max(0.15f, 1.0f + wave * SNOW_UNEVENNESS * 1.6f) * edge;
        }
    }

    // add a small soft hill from one snowflake
    void add(float x) {
        float sigma = rnd(5.0f, 15.0f), amount = SNOW_GROW * rnd(0.5f, 1.4f);
        float center = (x - left) / CELL, s = sigma / CELL;
        int a = std::max(0, (int)(center - 3 * s)), b = std::min((int)h.size() - 1, (int)(center + 3 * s) + 1);
        for (int i = a; i <= b; i++) {
            if (!open[i] || limit[i] <= 0) continue;
            float d = (i - center) / s;
            float room = std::max(0.0f, 1.0f - h[i] / limit[i]);
            h[i] += amount * std::exp(-0.5f * d * d) * std::sqrt(room);
        }
    }

    void soften(float dt) {
        float k = std::min(0.25f, SNOW_SOFTNESS * dt);
        float prev = h[0];
        for (size_t i = 1; i + 1 < h.size(); i++) {
            float cur = h[i];
            h[i] += k * (prev + h[i + 1] - 2 * cur);
            prev = cur;
        }
    }
};

static void addLoose(std::vector<Flake>& flakes, float x, float y, float vx, float vy) {
    if (flakes.size() > 2500) return;
    flakes.push_back({ x, y, vx, vy, rnd(1.2f, 3.2f), 0, true });
}

// graphics
static ComPtr<ID3D11Device> d3d;
static ComPtr<ID2D1Factory1> d2dFactory;
static ComPtr<ID2D1Device> d2dDevice;
static ComPtr<IDCompositionDevice> dcomp;

static bool initGraphics() {
    D2D1_FACTORY_OPTIONS opt = {};
    if (!d2dFactory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opt,
                                                (void**)d2dFactory.GetAddressOf()))) return false;
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr)) &&
        FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr)))
        return false;
    ComPtr<IDXGIDevice> dxgi;
    if (FAILED(d3d.As(&dxgi))) return false;
    if (FAILED(d2dFactory->CreateDevice(dxgi.Get(), &d2dDevice))) return false;
    return SUCCEEDED(DCompositionCreateDevice(dxgi.Get(), __uuidof(IDCompositionDevice), (void**)dcomp.ReleaseAndGetAddressOf()));
}

struct Overlay {
    HMONITOR mon = nullptr;
    RECT area = {}, work = {};
    HWND hwnd = nullptr;
    bool visible = false;
    std::vector<Flake> flakes;
    Surface ground;

    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID2D1DeviceContext> dc;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID2D1RadialGradientBrush> flakeBrush;
    ComPtr<ID2D1LinearGradientBrush> snowBrush;

    ~Overlay() {
        target.Reset(); visual.Reset(); dc.Reset(); swap.Reset();
        if (hwnd) DestroyWindow(hwnd);
    }

    bool create() {
        int w = area.right - area.left, h = area.bottom - area.top - 1;  // -1 so Windows does not think it is full screen app
        hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST |
                               WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                               L"SnowOverlay", L"", WS_POPUP, area.left, area.top, w, h,
                               nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!hwnd) return false;
        SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);

        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(d3d.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) ||
            FAILED(adapter->GetParent(__uuidof(IDXGIFactory2), (void**)factory.GetAddressOf()))) return false;

        DXGI_SWAP_CHAIN_DESC1 sd = {};
        sd.Width = w; sd.Height = h;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        if (FAILED(factory->CreateSwapChainForComposition(d3d.Get(), &sd, nullptr, &swap))) return false;

        if (FAILED(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) return false;
        ComPtr<IDXGISurface> back;
        if (FAILED(swap->GetBuffer(0, __uuidof(IDXGISurface), (void**)back.GetAddressOf()))) return false;
        D2D1_BITMAP_PROPERTIES1 bp = {};
        bp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        bp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
        bp.dpiX = bp.dpiY = 96;
        bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        ComPtr<ID2D1Bitmap1> bmp;
        if (FAILED(dc->CreateBitmapFromDxgiSurface(back.Get(), &bp, &bmp))) return false;
        dc->SetTarget(bmp.Get());

        if (FAILED(dcomp->CreateTargetForHwnd(hwnd, TRUE, &target)) || FAILED(dcomp->CreateVisual(&visual))) return false;
        visual->SetContent(swap.Get());
        target->SetRoot(visual.Get());
        dcomp->Commit();

        // soft round snowflake with size 1, later we only make it bigger
        D2D1_GRADIENT_STOP fs[] = { { 0.0f, D2D1::ColorF(1, 1, 1, 0.97f) }, { 0.55f, D2D1::ColorF(0.96f, 0.98f, 1, 0.88f) },
                                    { 1.0f, D2D1::ColorF(0.85f, 0.91f, 1, 0.0f) } };
        ComPtr<ID2D1GradientStopCollection> fc, sc;
        dc->CreateGradientStopCollection(fs, 3, &fc);
        dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 1, 1),
                                      fc.Get(), &flakeBrush);
        D2D1_GRADIENT_STOP ss[] = { { 0.0f, D2D1::ColorF(1, 1, 1, 0.98f) }, { 1.0f, D2D1::ColorF(0.82f, 0.89f, 0.98f, 0.98f) } };
        dc->CreateGradientStopCollection(ss, 2, &sc);
        dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)),
                                      sc.Get(), &snowBrush);
        return flakeBrush && snowBrush;
    }

    void show(bool on) {
        if (on == visible) return;
        visible = on;
        ShowWindow(hwnd, on ? SW_SHOWNOACTIVATE : SW_HIDE);
    }

    // draw snow with smooth curves
    void drawSurface(const Surface& s) {
        int n = (int)s.h.size();
        float base = s.top - area.top + 2.0f, x0 = s.left - area.left;
        int i = 0;
        while (i < n) {
            while (i < n && (!s.open[i] || s.h[i] < 0.4f)) i++;
            int a = i;
            while (i < n && s.open[i] && s.h[i] >= 0.4f) i++;
            int b = i - 1;
            if (b - a < 1) continue;

            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(d2dFactory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
            auto pt = [&](int k) {
                float x = x0 + std::min(k * CELL, s.width);
                return D2D1::Point2F(x, base - 2.0f - s.h[k]);
            };
            float startX = std::max(x0, x0 + a * CELL - CELL), endX = std::min(x0 + s.width, x0 + b * CELL + CELL);
            sink->BeginFigure(D2D1::Point2F(startX, base), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(startX, pt(a).y), pt(a)));
            for (int k = a + 1; k < b; k++) {
                D2D1_POINT_2F p = pt(k), q = pt(k + 1);
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(p, D2D1::Point2F((p.x + q.x) / 2, (p.y + q.y) / 2)));
            }
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(pt(b), D2D1::Point2F(endX, base)));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();

            snowBrush->SetStartPoint(D2D1::Point2F(0, base - SNOW_MAX_HEIGHT));
            snowBrush->SetEndPoint(D2D1::Point2F(0, base));
            dc->FillGeometry(path.Get(), snowBrush.Get());
        }
    }

    bool draw(const std::vector<Surface*>& surfaces) {
        dc->BeginDraw();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        for (Surface* s : surfaces) drawSurface(*s);
        D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F(0, 0), 1, 1);
        for (const Flake& f : flakes) {
            float x = f.x - area.left, y = f.y - area.top;
            if (y < -10) continue;
            dc->SetTransform(D2D1::Matrix3x2F::Scale(f.r, f.r) * D2D1::Matrix3x2F::Translation(x, y));
            dc->FillEllipse(e, flakeBrush.Get());
        }
        return SUCCEEDED(dc->EndDraw()) && SUCCEEDED(swap->Present(0, 0));
    }
};

// app
static std::vector<std::unique_ptr<Overlay>> overlays;
static std::map<HWND, Surface> onWindows;
static float density = 1.0f, simTime = 0;
static bool paused = false, rebuild = true;
static POINT lastMouse;

static BOOL CALLBACK MonitorProc(HMONITOR m, HDC, LPRECT, LPARAM) {
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(m, &mi);
    auto o = std::make_unique<Overlay>();
    o->mon = m;
    o->area = mi.rcMonitor;
    o->work = mi.rcWork;
    o->ground.ground = true;
    if (o->create()) overlays.push_back(std::move(o));
    return TRUE;
}

static void buildOverlays() {
    overlays.clear();
    d2dDevice.Reset(); dcomp.Reset(); d3d.Reset();
    if (initGraphics()) EnumDisplayMonitors(nullptr, nullptr, MonitorProc, 0);
    rebuild = overlays.empty();
}

// snow can lie only where the desktop is above the edge, not another window
static void updateOpen(Surface& s, const std::vector<Win>& wins, size_t self) {
    for (size_t i = 0; i < s.h.size(); i++) {
        POINT p = { (LONG)(s.left + std::min(i * CELL, s.width - 1)), (LONG)s.top - 2 };
        bool open = true;
        for (size_t j = 0; j < wins.size() && open; j++)
            if (j != self && PtInRect(&wins[j].rc, p)) open = false;
        s.open[i] = open;
    }
}

// snow on windows, it falls down when you move the window
static void updateWindowSurfaces(const std::vector<Win>& wins, std::vector<Surface*>& out) {
    for (auto& kv : onWindows) kv.second.alive = false;
    for (size_t k = 0; k < wins.size(); k++) {
        const Win& w = wins[k];
        if (w.full) continue;
        Surface& s = onWindows[w.hwnd];
        float l = (float)w.rc.left, t = (float)w.rc.top, width = (float)(w.rc.right - w.rc.left);
        float dx = l - s.left, dy = t - s.top;
        float moved = s.placed ? std::fabs(dx) + std::fabs(dy) + std::fabs(width - s.width) * 0.5f : 0;
        s.place(l, t, width);
        s.alive = s.placed = true;
        updateOpen(s, wins, k);
        if (moved > 1.0f) {
            float part = std::min(0.6f, moved / WINDOW_SHAKE);
            for (size_t i = 0; i < s.h.size(); i++) {
                if (s.h[i] < 0.5f) continue;
                float amount = s.h[i] * part * rnd(0.5f, 1.5f);
                s.h[i] = std::max(0.0f, s.h[i] - amount);
                if (s.open[i] && rnd(0, 1) < amount * 0.35f)
                    for (auto& o : overlays)
                        if (o->mon == w.mon)
                            addLoose(o->flakes, s.left + i * CELL, s.top - rnd(0, s.h[i] + 3),
                                     rnd(-25, 25) - dx * 3, rnd(-60, 10));
            }
        }
        out.push_back(&s);
    }
    for (auto it = onWindows.begin(); it != onWindows.end();) {
        if (it->second.alive) ++it; else it = onWindows.erase(it);
    }
}

// shake off snow with mouse
static void brush(Overlay& o, const std::vector<Surface*>& surfaces, POINT from, POINT to) {
    float dx = (float)(to.x - from.x), dy = (float)(to.y - from.y);
    float dist = std::sqrt(dx * dx + dy * dy);
    if (dist < 1.5f) return;
    int steps = std::min(60, (int)(dist / 12) + 1);
    for (int step = 1; step <= steps; step++) {
        float mx = from.x + dx * step / steps, my = from.y + dy * step / steps;
        POINT p = { (LONG)mx, (LONG)my };
        if (!PtInRect(&o.area, p)) continue;
        for (Surface* s : surfaces) {
            if (my < s->top - SNOW_MAX_HEIGHT * 2 || my > s->top + 14) continue;
            int a = std::max(0, (int)((mx - BRUSH_RADIUS - s->left) / CELL));
            int b = std::min((int)s->h.size() - 1, (int)((mx + BRUSH_RADIUS - s->left) / CELL));
            for (int i = a; i <= b; i++) {
                if (!s->open[i] || s->h[i] < 0.4f) continue;
                float d = std::fabs(s->left + i * CELL - mx) / BRUSH_RADIUS;
                if (d >= 1) continue;
                float amount = s->h[i] * (1 - d * d);  // soft hole without sharp edges
                s->h[i] -= amount;
                if (rnd(0, 1) < amount * 0.12f)
                    addLoose(o.flakes, s->left + i * CELL, s->top - rnd(0, amount),
                             dx * rnd(1, 5) + rnd(-20, 20), rnd(-110, -10));
            }
        }
    }
}

static void spawn(Overlay& o, float dt) {
    float w = (float)(o.area.right - o.area.left), h = (float)(o.area.bottom - o.area.top);
    int target = (int)(w * FLAKES_PER_PIXEL * density);
    int falling = 0;
    for (const Flake& f : o.flakes) if (!f.loose) falling++;
    bool first = falling == 0;
    int add = target - falling;
    if (!first) add = std::min(add, (int)(target * dt / 8.0f + rnd(0, 1)));
    for (int i = 0; i < add; i++) {
        float r = rnd(0, 1);
        r = FLAKE_MIN_RADIUS + (FLAKE_MAX_RADIUS - FLAKE_MIN_RADIUS) * r * r;  // more small flakes than big ones
        float y = first ? o.area.top - rnd(0, h) : o.area.top - rnd(5, 40);
        o.flakes.push_back({ o.area.left + rnd(0, w), y, 0, (22 + r * 17 + rnd(-6, 6)) * FALL_SPEED, r, rnd(0, 6.28f), false });
    }
}

static void moveFlakes(Overlay& o, const std::vector<Surface*>& surfaces, float dt) {
    float wind = std::sin(simTime * 0.17f) * WIND_STRENGTH * 0.6f;
    size_t kept = 0;
    for (size_t i = 0; i < o.flakes.size(); i++) {
        Flake f = o.flakes[i];
        float oldY = f.y;
        if (f.loose) {
            f.vy += 520 * dt;
            f.vx *= std::max(0.0f, 1 - 2.0f * dt);
            f.x += f.vx * dt;
        } else {
            f.x += (std::sin(simTime * 1.1f + f.phase) * WIND_STRENGTH + wind * (f.r / FLAKE_MAX_RADIUS)) * dt;
        }
        f.y += f.vy * dt;

        bool gone = f.y > o.area.bottom + 5;
        if (!f.loose) {  // if flake goes out on one side, it comes back on other side
            if (f.x < o.area.left) f.x += o.area.right - o.area.left;
            else if (f.x >= o.area.right) f.x -= o.area.right - o.area.left;
        }
        if (!gone && !f.loose) {
            for (Surface* s : surfaces) {
                int c = (int)((f.x - s->left) / CELL + 0.5f);
                if (f.x < s->left || f.x > s->left + s->width || c >= (int)s->h.size() || !s->open[c]) continue;
                if (s->top - o.area.top < 8) continue;
                float level = s->top - s->h[c];
                if (oldY <= level && f.y >= level) { s->add(f.x); gone = true; break; }
            }
        }
        if (!gone) o.flakes[kept++] = f;
    }
    o.flakes.resize(kept);
}

// one frame. returns false when there is nothing to draw and we can sleep
static bool step(float dt) {
    if (rebuild) buildOverlays();
    POINT mouse, from = lastMouse;
    GetCursorPos(&mouse);
    lastMouse = mouse;

    std::vector<Win> wins;
    if (!paused) EnumWindows(EnumProc, (LPARAM)&wins);

    std::vector<Overlay*> active;
    for (auto& o : overlays) {
        bool covered = paused;
        for (const Win& w : wins)
            if (w.full && w.mon == o->mon) covered = true;
        if (covered) { o->show(false); o->flakes.erase(std::remove_if(o->flakes.begin(), o->flakes.end(),
                        [](const Flake& f) { return f.loose; }), o->flakes.end()); }
        else active.push_back(o.get());
    }
    if (active.empty()) return false;

    simTime += dt;
    std::vector<Surface*> surfaces;
    updateWindowSurfaces(wins, surfaces);
    for (Overlay* o : active) {
        float l = (float)o->work.left, t = (float)std::min(o->work.bottom, o->area.bottom - 2);
        o->ground.place(l, t, (float)(o->work.right - o->work.left));
        updateOpen(o->ground, wins, wins.size());
        surfaces.push_back(&o->ground);
    }
    for (Surface* s : surfaces) s->soften(dt);

    for (Overlay* o : active) {
        std::vector<Surface*> here;
        for (Surface* s : surfaces)
            if (s->left < o->area.right && s->left + s->width > o->area.left &&
                s->top >= o->area.top && s->top <= o->area.bottom)
                here.push_back(s);
        brush(*o, here, from, mouse);
        spawn(*o, dt);
        moveFlakes(*o, here, dt);
        if (!o->draw(here)) rebuild = true;  // for example video driver restarted
        o->show(true);
    }
    return true;
}

// icon near the clock
const UINT WM_TRAY = WM_APP + 1;
const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static NOTIFYICONDATAW nid = {};
static UINT taskbarCreated;

static HICON makeIcon() {
    DWORD px[32 * 32] = {};
    for (int i = 0; i < 6; i++) {
        float a = i * 3.14159f / 3;
        for (float d = 0; d < 14; d += 0.5f) {
            int x = (int)(16 + std::cos(a) * d), y = (int)(16 + std::sin(a) * d);
            for (int oy = 0; oy < 2; oy++)
                for (int ox = 0; ox < 2; ox++) px[(y + oy) * 32 + x + ox] = 0xFF60C8FF;
        }
    }
    BYTE mask[32 * 4] = {};
    return CreateIcon(GetModuleHandleW(nullptr), 32, 32, 1, 32, mask, (BYTE*)px);
}

static bool autostartOn() {
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"DesktopSnow", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

static void toggleAutostart() {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    if (autostartOn()) RegDeleteValueW(k, L"DesktopSnow");
    else {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring v = L"\"" + std::wstring(path) + L"\"";
        RegSetValueExW(k, L"DesktopSnow", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    }
    RegCloseKey(k);
}

static HANDLE appMutex;
static bool updating = false;
static bool silentCheck = false;  // automatic check, do not show messages
static int checkTries = 0;
const UINT_PTR CHECK_TIMER = 1;

static int ask(const wchar_t* key, UINT flags) {
    return MessageBoxW(nullptr, tr(key), tr(L"tray"), flags | MB_TOPMOST | MB_SETFOREGROUND);
}

static void updateTip() {
    lstrcpynW(nid.szTip, tr(L"tray"), 128);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void showMenu(HWND h) {
    HMENU m = CreatePopupMenu(), langs = CreatePopupMenu();
    std::vector<std::wstring> codes = langList();
    AppendMenuW(langs, MF_STRING | (chosenLang.empty() ? MF_CHECKED : 0), 99, tr(L"lang_auto"));
    for (size_t i = 0; i < codes.size(); i++) {
        std::map<std::wstring, std::wstring> t;
        readLang(codes[i], t);
        std::wstring name = t.count(L"name") ? t[L"name"] : codes[i];
        AppendMenuW(langs, MF_STRING | (chosenLang == codes[i] ? MF_CHECKED : 0), 100 + i, name.c_str());
    }
    AppendMenuW(m, MF_STRING | (paused ? MF_CHECKED : 0), 1, tr(L"pause"));
    AppendMenuW(m, MF_STRING | (density < 0.7f ? MF_CHECKED : 0), 2, tr(L"snow_low"));
    AppendMenuW(m, MF_STRING | (density >= 0.7f && density < 1.5f ? MF_CHECKED : 0), 3, tr(L"snow_mid"));
    AppendMenuW(m, MF_STRING | (density >= 1.5f ? MF_CHECKED : 0), 4, tr(L"snow_high"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 5, tr(L"clear"));
    AppendMenuW(m, MF_STRING | (autostartOn() ? MF_CHECKED : 0), 6, tr(L"autostart"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)langs, tr(L"language"));
    std::wstring upd = std::wstring(tr(L"update")) + L" (" + APP_VERSION + L")";
    AppendMenuW(m, MF_STRING | (updating ? MF_GRAYED : 0), 8, upd.c_str());
    AppendMenuW(m, MF_STRING, 7, tr(L"exit"));
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(h);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, h, nullptr);
    DestroyMenu(m);  // also removes the language submenu
    if (cmd == 1) paused = !paused;
    if (cmd == 2) density = 0.4f;
    if (cmd == 3) density = 1.0f;
    if (cmd == 4) density = 2.2f;
    if (cmd >= 2 && cmd <= 4) for (auto& o : overlays) o->flakes.clear();
    if (cmd == 5) {
        onWindows.clear();
        for (auto& o : overlays) std::fill(o->ground.h.begin(), o->ground.h.end(), 0.0f);
    }
    if (cmd == 6) toggleAutostart();
    if (cmd == 7) PostQuitMessage(0);
    if (cmd == 8 && !updating) {
        updating = true;
        CloseHandle(CreateThread(nullptr, 0, checkThread, nullptr, 0, nullptr));
    }
    if (cmd == 99) { setLang(L""); updateTip(); }
    if (cmd >= 100 && cmd - 100 < (int)codes.size()) { setLang(codes[cmd - 100]); updateTip(); }
}

// Windows notification near the clock
static void notifyUpdate() {
    NOTIFYICONDATAW n = nid;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_INFO;
    lstrcpynW(n.szInfoTitle, (std::wstring(tr(L"tray")) + L" " + newTag).c_str(), 64);
    lstrcpynW(n.szInfo, tr(L"up_note"), 256);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

static void autoCheck(HWND h) {
    KillTimer(h, CHECK_TIMER);
    if (updating) return;
    updating = silentCheck = true;
    checkTries++;
    CloseHandle(CreateThread(nullptr, 0, checkThread, nullptr, 0, nullptr));
}

static void onChecked(WPARAM result) {
    if (silentCheck) {
        silentCheck = updating = false;
        if (result == 2) notifyUpdate();
        // no internet yet (PC just started): try again in one minute
        if (result == 0 && checkTries < 5) SetTimer(updateWindow, CHECK_TIMER, 60000, nullptr);
        return;
    }
    if (result == 2 && ask(L"up_ask", MB_YESNO | MB_ICONQUESTION) == IDYES) {
        CloseHandle(CreateThread(nullptr, 0, downloadThread, nullptr, 0, nullptr));
        return;
    }
    if (result == 1) ask(L"up_latest", MB_ICONINFORMATION);
    if (result == 0) ask(L"up_fail", MB_ICONWARNING);
    updating = false;
}

static void onDownloaded(WPARAM ok) {
    if (ok && installUpdate()) {
        CloseHandle(appMutex);  // so the new program can start
        ShellExecuteW(nullptr, L"open", exePath().c_str(), nullptr, exeDir().c_str(), SW_SHOWNORMAL);
        PostQuitMessage(0);
    } else {
        ask(L"up_fail", MB_ICONWARNING);
        updating = false;
    }
}

static LRESULT CALLBACK MainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TRAY && (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_LBUTTONUP)) { showMenu(h); return 0; }
    if (msg == WM_CLOSE) { PostQuitMessage(0); return 0; }  // the installer asks us to close
    if (msg == WM_TIMER && wp == CHECK_TIMER) { autoCheck(h); return 0; }
    if (msg == WM_TRAY && LOWORD(lp) == NIN_BALLOONUSERCLICK && !updating) {  // click on notification
        updating = true;
        onChecked(2);
        return 0;
    }
    if (msg == WM_CHECKED) { onChecked(wp); return 0; }
    if (msg == WM_DOWNLOADED) { onDownloaded(wp); return 0; }
    if (msg == WM_DISPLAYCHANGE || (msg == WM_SETTINGCHANGE && wp == SPI_SETWORKAREA)) rebuild = true;
    if (msg == taskbarCreated && taskbarCreated) Shell_NotifyIconW(NIM_ADD, &nid);  // explorer restarted, add the icon again
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    loadLangChoice();
    appMutex = CreateMutexW(nullptr, TRUE, L"DesktopSnowSingle");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        ask(L"running", MB_ICONINFORMATION);
        return 0;
    }
    DeleteFileW((exePath() + L".old").c_str());  // left after update
    // use real pixels when screen scale is 125%, 150% and so on
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    srand(GetTickCount());

    WNDCLASSW oc = {};
    oc.lpfnWndProc = DefWindowProcW;
    oc.hInstance = inst;
    oc.lpszClassName = L"SnowOverlay";
    RegisterClassW(&oc);
    WNDCLASSW mc = oc;
    mc.lpfnWndProc = MainProc;
    mc.lpszClassName = L"SnowMain";
    RegisterClassW(&mc);
    HWND main = CreateWindowExW(WS_EX_TOOLWINDOW, L"SnowMain", L"Snow", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);

    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    nid.cbSize = sizeof(nid);
    nid.hWnd = main;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = makeIcon();
    lstrcpynW(nid.szTip, tr(L"tray"), 128);
    updateWindow = main;
    Shell_NotifyIconW(NIM_ADD, &nid);
    // check for new version 10 seconds after start (not for local test builds)
    if (std::wstring(APP_VERSION) != L"v0.0.0") SetTimer(main, CHECK_TIMER, 10000, nullptr);
    GetCursorPos(&lastMouse);

    LARGE_INTEGER freq, prev, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);
    ULONGLONG lastTop = 0;
    MSG msg = {};
    while (msg.message != WM_QUIT) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) break;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (msg.message == WM_QUIT) break;

        QueryPerformanceCounter(&now);
        float dt = std::min(0.05f, (float)(now.QuadPart - prev.QuadPart) / freq.QuadPart);
        prev = now;

        if (step(dt)) {
            if (GetTickCount64() - lastTop > 1000) {
                lastTop = GetTickCount64();
                for (auto& o : overlays)
                    SetWindowPos(o->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            if (FAILED(DwmFlush())) Sleep(15);  // wait for next monitor frame, this makes it smooth
        } else {
            // full screen or pause: only check 2 times per second
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);
        }
    }
    Shell_NotifyIconW(NIM_DELETE, &nid);
    overlays.clear();
    return 0;
}

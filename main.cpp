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
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "config.h"
#include "lang.h"
#include "update.h"
#include "settings.h"
#include "verify.h"
#include "things.h"
#include "gui.h"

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

static HWND settingsWnd;
static bool picking = false;  // user is choosing a window

// windows
struct Win {
    HWND hwnd;
    RECT rc;
    HMONITOR mon;
    bool full;  // window is full screen
    bool popup; // menu or tooltip: covers snow, but gets no snow
};

static BOOL CALLBACK EnumProc(HWND h, LPARAM param) {
    auto& list = *reinterpret_cast<std::vector<Win>*>(param);
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && h != settingsWnd) {  // our settings window also gets snow
        wchar_t own[16] = L"";
        GetClassNameW(h, own, 16);
        if (wcscmp(own, L"#32768") && wcscmp(own, L"#32770")) return TRUE;  // but our menus still cover snow
    }
    int cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    if (ex & WS_EX_TRANSPARENT) return TRUE;  // click-through overlays
    wchar_t cls[96] = L"";
    GetClassNameW(h, cls, 96);
    std::wstring c = cls;
    if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" || c == L"Shell_SecondaryTrayWnd") return TRUE;
    // GetWindowTextLength of our own window would wait for the other thread, so we do not call it
    bool normal = !(ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) &&
                  (pid == GetCurrentProcessId() ? h == settingsWnd : GetWindowTextLengthW(h) != 0);
    bool menu = c == L"#32768" || c == L"Microsoft.UI.Content.PopupWindowSiteBridge" || c == L"Xaml_WindowedPopupClass" ||
                c == L"tooltips_class32" || ((GetWindowLongW(h, GWL_STYLE) & WS_POPUP) && (ex & WS_EX_TOPMOST));
    if (!normal && !menu) return TRUE;

    Win w;
    w.hwnd = h;
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &w.rc, sizeof(w.rc)))) GetWindowRect(h, &w.rc);
    w.popup = !normal || w.rc.right - w.rc.left < 120 || w.rc.bottom - w.rc.top < 60;
    if (w.rc.right - w.rc.left < 20 || w.rc.bottom - w.rc.top < 14) return TRUE;
    w.mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(w.mon, &mi);
    w.full = IsZoomed(h) || (w.rc.left <= mi.rcMonitor.left && w.rc.top <= mi.rcMonitor.top &&
                             w.rc.right >= mi.rcMonitor.right && w.rc.bottom >= mi.rcMonitor.bottom);
    if (w.popup) {
        // a very big invisible helper window must not hide all snow
        long long size = (long long)(w.rc.right - w.rc.left) * (w.rc.bottom - w.rc.top);
        long long screen = (long long)(mi.rcMonitor.right - mi.rcMonitor.left) * (mi.rcMonitor.bottom - mi.rcMonitor.top);
        if (size > screen * 6 / 10) return TRUE;
        w.full = false;
    }
    list.push_back(w);
    return TRUE;
}

// snow
const float CELL = 4.0f;

struct Flake {
    float x, y, vx, vy, r, phase;
    bool loose;  // snow that was shaken off, it falls fast and does not stick
    unsigned char color;  // for rainbow mode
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

struct Speck { float x, depth, r; unsigned char color; };  // colored spot inside the snow

// flat place where snow can lie
struct Surface {
    std::vector<Speck> specks;
    float left = 0, top = 0, width = 0;
    float maxScale = 1.0f;       // smaller things get less snow
    float heat = -1;             // seconds since the hot wire is on, -1 = no wire
    unsigned version = 0;
    std::vector<float> h, limit, dy;  // dy = shape of the top side
    std::vector<char> open, solid;    // open = false if other window covers this part
    unsigned seed = (unsigned)rand();
    bool alive = false, placed = false, ground = false;

    float yAt(int i) const { return top + dy[i]; }
    float maxHeight() const { return SNOW_MAX_HEIGHT * cfg.height / 100.0f * maxScale; }

    void place(float l, float t, float w) {
        left = l; top = t;
        size_t n = (size_t)std::max(2.0f, w / CELL + 1);
        if (n == h.size() && w == width && version == shapeVersion) return;
        width = w;
        version = shapeVersion;
        h.resize(n, 0.0f);
        dy.resize(n, 0.0f);
        open.resize(n, 0);
        solid.resize(n, 1);
        limit.resize(n);
        float unevenness = SNOW_UNEVENNESS * cfg.uneven / 100.0f;
        for (size_t i = 0; i < n; i++) {
            float x = i * CELL;
            float wave = (noise(x / 90.0f, seed) - 0.5f) * 1.5f + (noise(x / 26.0f, seed + 7) - 0.5f) * 0.6f;
            float edge = ground ? 1.0f : std::min(1.0f, std::sqrt(std::max(0.0f, std::min(x, w - x)) / (24.0f * maxScale)));
            limit[i] = maxHeight() * std::max(0.15f, 1.0f + wave * unevenness * 1.6f) * edge;
            h[i] = std::min(h[i], limit[i] * 1.2f);
        }
    }

    // add a small soft hill from one snowflake
    void add(float x, unsigned char color) {
        int at = (int)((x - left) / CELL);
        if (cfg.rainbow && at >= 0 && at < (int)h.size() && open[at]) {
            if (specks.size() >= 700) specks.erase(specks.begin() + rand() % specks.size());
            specks.push_back({ x - left, h[at], rnd(4.0f, 8.0f), color });
        }
        float sigma = rnd(5.0f, 15.0f), amount = SNOW_GROW * rnd(0.5f, 1.4f) * std::sqrt(maxScale);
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
        // forget colors of snow that is not there anymore
        specks.erase(std::remove_if(specks.begin(), specks.end(), [&](const Speck& s) {
                         size_t i = (size_t)std::max(0.0f, s.x / CELL);
                         return !cfg.rainbow || i >= h.size() || s.depth > h[i] + 2;
                     }), specks.end());
        float k = std::min(0.25f, SNOW_SOFTNESS * dt);
        float prev = h[0];
        for (size_t i = 1; i + 1 < h.size(); i++) {
            float cur = h[i];
            h[i] += k * (prev + h[i + 1] - 2 * cur);
            prev = cur;
        }
    }
};

struct Ball {
    float x, y, vx, vy, r, angle, rest;  // rest = seconds it lies without moving
    unsigned seed;                       // shape of the lumps
    bool resting;
    int kind;              // 0 normal, 1 thrown by the snowman, 2 caught from him, 3 snowman war
    bool thrown, passed;   // passed = it flew close to the snowman
    unsigned on;           // seed of the ball under this one
    unsigned owner;        // war: who threw it, 0 = snowman with the scarf
};
static std::vector<Ball> balls;
static Ball inHand = {};           // ball that the mouse pushes or holds
static bool holding = false;       // middle button is down
static bool grabbing = false;      // left button holds a ball

static void addLoose(std::vector<Flake>& flakes, float x, float y, float vx, float vy) {
    if (flakes.size() > 3000) return;
    flakes.push_back({ x, y, vx, vy, rnd(1.2f, 3.2f), 0, true, (unsigned char)(rand() % 7) });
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

#include "fun.h"
#include "eggs.h"

struct Overlay {
    HMONITOR mon = nullptr;
    RECT area = {}, work = {};
    HWND hwnd = nullptr;
    bool visible = false;
    ULONGLONG coveredSince = 0;
    std::vector<Flake> flakes;
    Surface ground;

    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID2D1DeviceContext> dc;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID2D1RadialGradientBrush> flakeBrush;
    ComPtr<ID2D1LinearGradientBrush> snowBrush;
    ComPtr<ID2D1SolidColorBrush> wireBrush, paint;
    ComPtr<ID2D1RadialGradientBrush> rainbow[7];
    int madeColor = -1;

    ~Overlay() {
        target.Reset(); visual.Reset(); dc.Reset(); swap.Reset();
        if (hwnd) DestroyWindow(hwnd);
    }

    // soft round snowflake with size 1, later we only make it bigger
    ComPtr<ID2D1RadialGradientBrush> softDot(unsigned c) {
        D2D1_GRADIENT_STOP fs[] = { { 0.0f, rgb(c, 0.97f) }, { 0.55f, rgb(mix(c, 0xD8E6FF, 0.12f), 0.88f) },
                                    { 1.0f, rgb(mix(c, 0xC8DCFF, 0.3f), 0.0f) } };
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> brush;
        if (SUCCEEDED(dc->CreateGradientStopCollection(fs, 3, &stops)))
            dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 1, 1),
                                          stops.Get(), &brush);
        return brush;
    }

    bool makeColors(int color) {
        madeColor = color;
        flakeBrush = softDot(color);
        D2D1_GRADIENT_STOP ss[] = { { 0.0f, rgb(color, 0.98f) }, { 1.0f, rgb(mix(color, color == SNOW_WHITE ? 0xC6DCF8 : 0x203050, color == SNOW_WHITE ? 1.0f : 0.18f), 0.98f) } };
        ComPtr<ID2D1GradientStopCollection> sc;
        snowBrush.Reset();
        if (SUCCEEDED(dc->CreateGradientStopCollection(ss, 2, &sc)))
            dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)),
                                          sc.Get(), &snowBrush);
        return flakeBrush && snowBrush;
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

        for (int n = 0; n < 7; n++) rainbow[n] = softDot(RAINBOW[n]);
        dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &paint);
        if (!makeColors(cfg.rainbow ? SNOW_WHITE : cfg.color)) return false;
        dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &wireBrush);
        return rainbow[6] && wireBrush && paint;
    }

    void show(bool on) {
        if (on == visible) return;
        visible = on;
        ShowWindow(hwnd, on ? SW_SHOWNOACTIVATE : SW_HIDE);
    }

    // draw snow with smooth curves
    void drawSurface(const Surface& s) {
        int n = (int)s.h.size();
        float x0 = s.left - area.left;
        auto px = [&](int k) { return x0 + std::min(k * CELL, s.width); };
        auto base = [&](int k) { return s.yAt(k) - area.top + 2.0f; };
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
            auto pt = [&](int k) { return D2D1::Point2F(px(k), base(k) - 2.0f - s.h[k]); };
            float startX = std::max(x0, px(a) - CELL), endX = std::min(x0 + s.width, px(b) + CELL);
            float low = base(a), high = pt(a).y;
            sink->BeginFigure(D2D1::Point2F(startX, base(a)), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(startX, pt(a).y), pt(a)));
            for (int k = a + 1; k < b; k++) {
                D2D1_POINT_2F p = pt(k), q = pt(k + 1);
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(p, D2D1::Point2F((p.x + q.x) / 2, (p.y + q.y) / 2)));
            }
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(pt(b), D2D1::Point2F(endX, base(b))));
            for (int k = b; k >= a; k--) {  // bottom side follows the shape of the thing
                sink->AddLine(D2D1::Point2F(px(k), base(k)));
                low = std::max(low, base(k));
                high = std::min(high, pt(k).y);
            }
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();

            snowBrush->SetStartPoint(D2D1::Point2F(0, high));
            snowBrush->SetEndPoint(D2D1::Point2F(0, std::max(low, high + 1)));
            dc->FillGeometry(path.Get(), snowBrush.Get());

            if (cfg.rainbow && !s.specks.empty()) {  // colored layers, only inside the snow
                dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), path.Get()), nullptr);
                for (const Speck& p : s.specks) {
                    int c = (int)(p.x / CELL);
                    if (c < a || c > b) continue;
                    dc->SetTransform(D2D1::Matrix3x2F::Scale(p.r * 1.8f, p.r) *
                                     D2D1::Matrix3x2F::Translation(x0 + p.x, base(c) - 2.0f - p.depth));
                    dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(0, 0), 1, 1), rainbow[p.color].Get());
                }
                dc->SetTransform(D2D1::Matrix3x2F::Identity());
                dc->PopLayer();
            }
        }
    }

    // wire on excluded windows: dark first, then it gets hot
    void drawWire(const Surface& s) {
        float t = std::min(1.0f, std::max(0.0f, (s.heat - 1.5f) / 3.0f));
        float y = s.top - area.top + 2.0f, x0 = s.left - area.left;
        float flicker = 0.92f + 0.08f * std::sin(s.heat * 7);
        for (int i = 0; i + 1 < (int)s.h.size(); i++) {
            if (!s.open[i]) continue;
            float xa = x0 + i * CELL, xb = std::min(x0 + (i + 1) * CELL, x0 + s.width);
            if (xb <= xa || i < 2 || (i + 2) * CELL > s.width) continue;
            D2D1_POINT_2F a = D2D1::Point2F(xa, y + (i % 2 ? 2.0f : -2.0f)), b = D2D1::Point2F(xb, y + (i % 2 ? -2.0f : 2.0f));
            if (t > 0) {
                wireBrush->SetColor(D2D1::ColorF(1.0f, 0.3f, 0.02f, 0.22f * t * flicker));
                dc->DrawLine(a, b, wireBrush.Get(), 7.0f);
            }
            wireBrush->SetColor(D2D1::ColorF(0.28f + 0.72f * t, 0.28f + 0.3f * t * flicker, 0.3f - 0.2f * t, 1.0f));
            dc->DrawLine(a, b, wireBrush.Get(), 1.8f);
        }
    }

    void drawDot(float x, float y, float r, float opacity) {
        flakeBrush->SetOpacity(opacity);
        dc->SetTransform(D2D1::Matrix3x2F::Scale(r, r) * D2D1::Matrix3x2F::Translation(x - area.left, y - area.top));
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(0, 0), 1, 1), flakeBrush.Get());
        flakeBrush->SetOpacity(1.0f);
    }

    // lumpy snowball, the lumps and dents turn when it rolls
    void drawBall(const Ball& b) {
        static const int N = 16;  // static, so MSVC allows it in a lambda
        unsigned c = cfg.rainbow ? SNOW_WHITE : cfg.color;
        if (b.kind == 1 || b.kind == 2 || (b.kind == 3 && !b.owner)) c = mix(c, 0x7FC8FF, 0.4f);  // the snowman's ball is a bit blue
        auto hash = [&](int i) { return noise((float)i, b.seed); };
        auto point = [&](float a, float d) {
            return D2D1::Point2F(b.x - area.left + std::cos(a + b.angle) * d, b.y - area.top + std::sin(a + b.angle) * d);
        };
        D2D1_POINT_2F p[N];
        for (int i = 0; i < N; i++) p[i] = point(i * 6.2832f / N, b.r * (0.84f + 0.3f * hash(i)));
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(d2dFactory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
        auto mid = [&](int i) { return D2D1::Point2F((p[i].x + p[(i + 1) % N].x) / 2, (p[i].y + p[(i + 1) % N].y) / 2); };
        sink->BeginFigure(mid(N - 1), D2D1_FIGURE_BEGIN_FILLED);
        for (int i = 0; i < N; i++) sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(p[i], mid(i)));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        paint->SetColor(rgb(mix(c, 0x9DB8DC, 0.35f), 1.0f));
        dc->FillGeometry(path.Get(), paint.Get());

        dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), path.Get()), nullptr);
        float x = b.x - area.left, y = b.y - area.top;
        paint->SetColor(rgb(c, 1.0f));  // light side, it does not turn
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x - b.r * 0.18f, y - b.r * 0.22f), b.r * 0.92f, b.r * 0.92f), paint.Get());
        for (int i = 0; i < 9; i++) {  // dents and lumps
            D2D1_POINT_2F q = point(hash(i + 20) * 6.28f, b.r * (0.2f + 0.7f * hash(i + 40)));
            float size = b.r * (0.08f + 0.16f * hash(i + 60));
            paint->SetColor(rgb(mix(c, 0x86A4CE, 0.5f), 0.45f));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(q.x + size * 0.3f, q.y + size * 0.3f), size, size), paint.Get());
            paint->SetColor(rgb(c, 0.95f));
            dc->FillEllipse(D2D1::Ellipse(q, size * 0.85f, size * 0.85f), paint.Get());
        }
        dc->PopLayer();
    }

    void drawBalls() {
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        for (const Ball& b : balls) drawBall(b);
        if ((holding || grabbing) && inHand.r > 0) drawBall(inHand);
    }

    bool draw(const std::vector<Surface*>& surfaces) {
        int color = cfg.rainbow ? SNOW_WHITE : cfg.color;
        if (color != madeColor && !makeColors(color)) return false;
        dc->BeginDraw();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        drawAurora(dc.Get(), paint.Get(), (float)(area.right - area.left), (float)(area.bottom - area.top));
        drawMade(dc.Get(), paint.Get(), (float)area.left, (float)area.top);
        if (snowman.mon == mon || scarf.alive)  // before the snow, so snow covers his feet
            drawSnowman(dc.Get(), paint.Get(), (float)area.left, (float)area.top);
        if (snowman.mon == mon) drawFlag(dc.Get(), paint.Get(), (float)area.left, (float)area.top);
        for (Surface* s : surfaces) {
            if (s->heat >= 0) drawWire(*s);
            drawSurface(*s);
        }
        D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F(0, 0), 1, 1);
        for (const Flake& f : flakes) {
            float x = f.x - area.left, y = f.y - area.top;
            if (y < -10) continue;
            dc->SetTransform(D2D1::Matrix3x2F::Scale(f.r * cfg.size / 100.0f, f.r * cfg.size / 100.0f) * D2D1::Matrix3x2F::Translation(x, y));
            dc->FillEllipse(e, cfg.rainbow || aurora > 0 ? rainbow[f.color].Get() : flakeBrush.Get());
        }
        drawBalls();
        drawSleigh(dc.Get(), paint.Get(), (float)area.left, (float)area.top);
        drawGift(dc.Get(), paint.Get(), (float)area.left, (float)area.top);
        drawFireworks(dc.Get(), paint.Get(), (float)area.left, (float)area.top);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        return SUCCEEDED(dc->EndDraw()) && SUCCEEDED(swap->Present(0, 0));
    }
};

// app
static std::vector<std::unique_ptr<Overlay>> overlays;
static std::map<HWND, Surface> onWindows;
static std::map<unsigned long long, Surface> onThings;
static float simTime = 0;
static std::atomic<bool> rebuild(true), quitting(false);
static CRITICAL_SECTION frameLock;  // the snow runs in its own thread, so windows and menus never freeze it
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

// snow can lie only where the desktop is above the edge, not another window.
// The hot wire is visible on every part that is not covered by a window in front.
static void updateOpen(Surface& s, const std::vector<Win>& wins, size_t self) {
    for (size_t i = 0; i < s.h.size(); i++) {
        LONG x = (LONG)(s.left + std::min(i * CELL, s.width - 1)), y = (LONG)s.yAt((int)i);
        LONG high = y - (LONG)s.h[i] - 3;
        bool open = s.solid[i] != 0;
        for (size_t j = 0; j < wins.size() && open; j++) {
            if (j == self) continue;
            const RECT& r = wins[j].rc;
            if (x < r.left || x >= r.right) continue;
            if (j < self) open = !(r.top < y + 3 && r.bottom > high);  // window in front
            else if (s.heat < 0 && !wins[j].popup) open = !(y - 2 >= r.top && y - 2 < r.bottom);
        }
        s.open[i] = open;
    }
}

// snow on windows, it falls down when you move the window
static void updateWindowSurfaces(const std::vector<Win>& wins, std::vector<Surface*>& out, float dt) {
    static std::map<HWND, std::wstring> names;
    for (auto& kv : onWindows) kv.second.alive = false;
    for (size_t k = 0; k < wins.size(); k++) {
        const Win& w = wins[k];
        if (w.full || w.popup) continue;
        Surface& s = onWindows[w.hwnd];
        float l = (float)w.rc.left, t = (float)w.rc.top, width = (float)(w.rc.right - w.rc.left);
        float dx = l - s.left, dyMove = t - s.top;
        float moved = s.placed ? std::fabs(dx) + std::fabs(dyMove) + std::fabs(width - s.width) * 0.5f : 0;
        s.place(l, t, width);
        s.alive = s.placed = true;

        bool excluded = false;
        if (!cfg.exclude.empty()) {
            auto it = names.find(w.hwnd);
            if (it == names.end()) it = names.emplace(w.hwnd, programName(w.hwnd)).first;
            excluded = cfg.exclude.count(it->second) != 0;
        }
        if (excluded) s.heat = std::max(0.0f, s.heat) + dt;
        else s.heat = -1;
        updateOpen(s, wins, k);

        float part = std::min(0.6f, moved / WINDOW_SHAKE * cfg.shake / 100.0f);
        float melt = s.heat > 2.0f ? 9.0f * dt : 0.0f;
        for (size_t i = 0; i < s.h.size(); i++) {
            s.h[i] = std::max(0.0f, s.h[i] - melt);
            if (moved <= 1.0f || s.h[i] < 0.5f) continue;
            float amount = std::min(s.h[i], s.h[i] * part * rnd(0.5f, 1.5f));
            s.h[i] -= amount;
            if (s.open[i] && rnd(0, 1) < amount * 0.35f)
                for (auto& o : overlays)
                    if (o->mon == w.mon)
                        addLoose(o->flakes, s.left + i * CELL, s.top - rnd(0, s.h[i] + 3), rnd(-25, 25) - dx * 3, rnd(-60, 10));
        }
        out.push_back(&s);
    }
    for (auto it = onWindows.begin(); it != onWindows.end();) {
        if (it->second.alive) ++it;
        else { names.erase(it->first); it = onWindows.erase(it); }
    }
}

// desktop icons and taskbar buttons
static void updateThingSurfaces(const std::vector<Win>& wins, std::vector<Surface*>& out) {
    std::vector<Thing> things;
    EnterCriticalSection(&thingsLock);
    things = foundThings;
    LeaveCriticalSection(&thingsLock);
    for (auto& kv : onThings) kv.second.alive = false;
    for (const Thing& t : things) {
        bool taskbar = t.maxScale < 0.3f;
        if (taskbar ? !cfg.taskbar : !cfg.icons) continue;
        Surface& s = onThings[t.key];
        s.maxScale = t.maxScale;
        s.place(t.left, t.top, t.width);
        s.alive = true;
        for (size_t i = 0; i < s.h.size(); i++) {
            size_t c = std::min(i, t.dy.size() - 1);
            // snow does not stick to very steep sides
            bool steep = c > 0 && c + 1 < t.dy.size() && std::fabs(t.dy[c + 1] - t.dy[c - 1]) > 14;
            s.dy[i] = t.dy[c];
            s.solid[i] = t.solid[c] && !steep;
        }
        updateOpen(s, taskbar ? std::vector<Win>() : wins, taskbar ? 0 : wins.size());
        out.push_back(&s);
    }
    for (auto it = onThings.begin(); it != onThings.end();) {
        if (it->second.alive) ++it; else it = onThings.erase(it);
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
            float radius = BRUSH_RADIUS * cfg.brush / 100.0f;
            int a = std::max(0, (int)((mx - radius - s->left) / CELL));
            int b = std::min((int)s->h.size() - 1, (int)((mx + radius - s->left) / CELL));
            for (int i = a; i <= b; i++) {
                if (!s->open[i] || s->h[i] < 0.4f) continue;
                if (my < s->yAt(i) - s->maxHeight() * 2 - 6 || my > s->yAt(i) + 14) continue;
                float d = std::fabs(s->left + i * CELL - mx) / radius;
                if (d >= 1) continue;
                float amount = s->h[i] * (1 - d * d);  // soft hole without sharp edges
                s->h[i] -= amount;
                if (rnd(0, 1) < amount * 0.12f)
                    addLoose(o.flakes, s->left + i * CELL, s->yAt(i) - rnd(0, amount),
                             dx * rnd(1, 5) + rnd(-20, 20), rnd(-110, -10));
            }
        }
    }
}

static void spawn(Overlay& o, float dt) {
    float w = (float)(o.area.right - o.area.left), h = (float)(o.area.bottom - o.area.top);
    int target = (int)(w * FLAKES_PER_PIXEL * cfg.amount / 100.0f);
    int falling = 0;
    for (const Flake& f : o.flakes) if (!f.loose) falling++;
    bool first = falling == 0;
    int add = target - falling;
    if (!first) add = std::min(add, (int)(target * dt / 8.0f + rnd(0, 1)));
    for (int i = 0; i < add; i++) {
        float r = rnd(0, 1);
        r = FLAKE_MIN_RADIUS + (FLAKE_MAX_RADIUS - FLAKE_MIN_RADIUS) * r * r;  // more small flakes than big ones
        float speed = (22 + r * 17 + rnd(-6, 6)) * FALL_SPEED;
        float y = first ? o.area.top - rnd(0, h) : o.area.top - rnd(5, 40);
        o.flakes.push_back({ o.area.left + rnd(0, w), y, 0, speed, r, rnd(0, 6.28f), false, (unsigned char)(rand() % 7) });
    }
}

static bool overTaskbarIcon(const std::vector<Surface*>& surfaces, float x) {
    for (const Surface* s : surfaces)
        if (s->maxScale < 0.3f && x >= s->left && x <= s->left + s->width) return true;
    return false;
}

static void moveFlakes(Overlay& o, const std::vector<Surface*>& surfaces, float dt) {
    float strength = WIND_STRENGTH * cfg.wind / 100.0f, speed = cfg.speed / 100.0f;
    float wind = std::sin(simTime * 0.17f) * strength * 0.6f;
    size_t kept = 0;
    for (size_t i = 0; i < o.flakes.size(); i++) {
        Flake f = o.flakes[i];
        float oldY = f.y;
        if (f.loose) {
            f.vy += 520 * dt;
            f.vx *= std::max(0.0f, 1 - 2.0f * dt);
            f.x += f.vx * dt;
        } else {
            f.x += (std::sin(simTime * 1.1f + f.phase) * strength + wind * (f.r / FLAKE_MAX_RADIUS)) * dt;
        }
        f.y += f.vy * dt * (f.loose ? 1.0f : speed);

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
                // let some flakes fly down to the taskbar icons
                if (s->ground && f.phase < 3.8f && overTaskbarIcon(surfaces, f.x)) continue;
                float level = s->yAt(c) - s->h[c];
                if (oldY <= level && f.y >= level) {
                    if (s->heat < 0) s->add(f.x, f.color);  // the hot wire melts snow
                    gone = true;
                    break;
                }
            }
        }
        if (!gone) o.flakes[kept++] = f;
    }
    o.flakes.resize(kept);
}

#include "balls.h"

static Overlay* wantSnowman = nullptr;  // put a snowman on this screen
static ULONGLONG showUntil = 0;         // fireworks show ends at this time

static void updateSnowman(const std::vector<Overlay*>& active, const std::vector<Win>& wins, POINT mouse) {
    if (wantSnowman && !snowman.alive) {
        Overlay& o = *wantSnowman;
        float w = (float)(o.work.right - o.work.left);
        snowman.scale = dpiScale(o.hwnd);
        snowman.x = o.work.left + rnd(0.15f, 0.85f) * w;
        int c = std::max(0, std::min((int)o.ground.h.size() - 1, (int)((snowman.x - o.ground.left) / CELL)));
        snowman.foot = o.ground.top - o.ground.h[c];  // on the taskbar or on the snow that is already there
        snowman.shownY = snowman.foot + 3;
        snowman.mon = o.mon;
        snowman.scarf = brightColor();
        snowman.alive = true;
        snowman.armed = false;
    }
    wantSnowman = nullptr;
    if (!snowman.alive) return;
    for (Overlay* o : active) {
        if (o->mon != snowman.mon) continue;
        int c = std::max(0, std::min((int)o->ground.h.size() - 1, (int)((snowman.x - o->ground.left) / CELL)));
        // if the snow under him is removed, he goes down
        snowman.shownY = std::max(snowman.foot, o->ground.top - o->ground.h[c]) + 3;
        snowman.visible = true;
        POINT feet = { (LONG)snowman.x, (LONG)(snowman.shownY - 30) };
        for (const Win& w : wins)
            if (PtInRect(&w.rc, feet)) snowman.visible = false;  // behind a window
        bool near_ = touchesSnowman((float)mouse.x, (float)mouse.y, 8);
        if (!near_) snowman.armed = true;
        else if (snowman.armed && !holding && !grabbing) crumbleSnowman(o->flakes);
    }
}

static void newYear(const std::vector<Overlay*>& active, float dt) {
    static int doneYear = 0;
    static float wait = 0;
    SYSTEMTIME t;
    GetLocalTime(&t);
    // if the screen with the gift was unplugged, the gift comes again
    bool seen = false;
    for (auto& o : overlays)
        if (gift.x >= o->area.left && gift.x < o->area.right) seen = true;
    if (!seen) gift.alive = false;
    // 1 January, until somebody opens the gift. At midnight the sleigh brings it,
    // later (PC was off, or a game was open) it already waits at the bottom
    if (t.wMonth == 1 && t.wDay == 1 && cfg.giftYear != t.wYear && !gift.alive && !sleigh.on) {
        POINT p;
        GetCursorPos(&p);
        Overlay* where = active[0];
        for (Overlay* o : active)
            if (o->mon == MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST)) where = o;
        float k = dpiScale(where->hwnd);
        if (t.wHour == 0 && t.wMinute < 5 && doneYear != t.wYear) startSleigh(where->area, k);
        else placeGift(where->work, k);
        doneYear = t.wYear;
    }
    wait -= dt;
    if (GetTickCount64() > showUntil || wait > 0) return;
    wait = rnd(0.15f, 0.5f);
    for (Overlay* o : active) {
        float w = (float)(o->area.right - o->area.left), h = (float)(o->area.bottom - o->area.top);
        launchRocket(o->area.left + rnd(0.08f, 0.92f) * w, (float)o->work.bottom, o->area.top + rnd(0.1f, 0.45f) * h, brightColor());
    }
}

// do the windows together hide the whole desktop of this screen? For example two windows side by side.
// We check many points, a few are allowed to be empty because of thin gaps between windows
static bool windowsCover(const Overlay& o, const std::vector<Win>& wins) {
    const LONG STEP = 12;
    int cols = (o.work.right - o.work.left + STEP / 2) / STEP;
    int rows = (o.work.bottom - o.work.top + STEP / 2) / STEP;
    int all = cols * rows, empty = 0;
    for (int row = 0; row < rows; row++)
        for (int col = 0; col < cols; col++) {
            POINT p = { o.work.left + STEP / 2 + col * STEP, o.work.top + STEP / 2 + row * STEP };
            bool inside = false;
            for (const Win& w : wins)
                if (!w.popup && PtInRect(&w.rc, p)) {
                    inside = true;
                    break;
                }
            if (!inside && ++empty * 100 > all) return false;  // more than 1% is free
        }
    return all > 0;
}

// one frame. returns false when there is nothing to draw and we can sleep
static bool step(float dt, const std::vector<Win>& wins) {
    POINT mouse, from = lastMouse;
    GetCursorPos(&mouse);
    lastMouse = mouse;

    if (!cfg.on) {  // snow is off: remove everything and sleep
        onWindows.clear();
        onThings.clear();
        forgetBalls();
        made.clear();
        buckets.clear();
        flagTime = aurora = 0;
        rockets.clear();
        sparks.clear();
        sleigh.on = gift.alive = false;
        snowman.alive = scarf.alive = false;
        for (auto& o : overlays) {
            o->flakes.clear();
            std::fill(o->ground.h.begin(), o->ground.h.end(), 0.0f);
            o->show(false);
        }
        return false;
    }

    std::vector<Overlay*> active;
    for (auto& o : overlays) {
        bool covered = false;
        for (const Win& w : wins)
            if (w.full && w.mon == o->mon) covered = true;
        if (!covered) covered = windowsCover(*o, wins);
        // a full screen app for 2 minutes: a snowman waits when it is closed
        if (covered) {
            if (!o->coveredSince) o->coveredSince = GetTickCount64();
        } else {
            if (o->coveredSince && GetTickCount64() - o->coveredSince >= 120000) wantSnowman = o.get();
            o->coveredSince = 0;
        }
        if (covered) { o->show(false); o->flakes.erase(std::remove_if(o->flakes.begin(), o->flakes.end(),
                        [](const Flake& f) { return f.loose; }), o->flakes.end()); }
        else active.push_back(o.get());
    }
    if (active.empty()) {
        nearForPush = false;
        EnterCriticalSection(&ballLock);
        ballSpots.clear();  // clicks go to the full screen app
        LeaveCriticalSection(&ballLock);
        return false;
    }

    simTime += dt;
    std::vector<Surface*> surfaces;
    updateWindowSurfaces(wins, surfaces, dt);
    updateThingSurfaces(wins, surfaces);
    for (Overlay* o : active) {
        float l = (float)o->work.left, t = (float)std::min(o->work.bottom, o->area.bottom - 2);
        o->ground.place(l, t, (float)(o->work.right - o->work.left));
        updateOpen(o->ground, wins, wins.size());
        surfaces.push_back(&o->ground);
    }
    for (Surface* s : surfaces) s->soften(dt);
    updateSnowman(active, wins, mouse);
    for (Overlay* o : active)  // the gift waits if its screen has a full screen app
        if (gift.x >= o->area.left && gift.x < o->area.right) {
            if (updateGift(dt, surfaces, o->area, from, mouse, leftGrab)) {
                showUntil = GetTickCount64() + 180000;  // fireworks for 3 minutes
                SYSTEMTIME t;
                GetLocalTime(&t);
                cfg.giftYear = t.wYear;  // one gift in a year
                saveSettings();
            }
            break;
        }
    snowballs(active, surfaces, wins, from, mouse, dt);
    newYear(active, dt);
    updateSleigh(dt);
    updateFireworks(dt);
    updateScarf(dt);
    updateBuckets(dt);
    updateMade([&](float x) -> std::vector<Flake>& {
        for (Overlay* o : active)
            if (x >= o->area.left && x < o->area.right) return o->flakes;
        return active[0]->flakes;
    }, wins);
    flagTime = std::max(0.0f, flagTime - dt);
    aurora = std::max(0.0f, aurora - dt);
    updateSky(dt);

    for (Overlay* o : active) {
        std::vector<Surface*> here;
        for (Surface* s : surfaces)
            if (s->left < o->area.right && s->left + s->width > o->area.left &&
                s->top >= o->area.top && s->top <= o->area.bottom)
                here.push_back(s);
        if (!holding && !grabbing) brush(*o, here, from, mouse);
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
static std::wstring toldTag;  // we show one notification for one version
// what the update button shows
enum { UP_IDLE, UP_CHECKING, UP_LATEST, UP_NEW, UP_FAIL, UP_LOADING, UP_FILE_WAIT, UP_FILE_READY, UP_FILE_BAD };
static int upState = UP_IDLE;
static const wchar_t* failText = L"up_fail_check";
static bool askFile = false;  // warning before installing a file
static ULONGLONG lastCheck = 0;
const UINT_PTR STATE_TIMER = 3;
const UINT_PTR CHECK_TIMER = 1, PICK_TIMER = 2;
const UINT WM_REOPEN = WM_APP + 9;

static int ask(const wchar_t* key, UINT flags) {
    return MessageBoxW(nullptr, tr(key), tr(L"tray"), flags | MB_TOPMOST | MB_SETFOREGROUND);
}

static void updateTip() {
    lstrcpynW(nid.szTip, tr(L"tray"), 128);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

const int HOTKEY_ID = 1;

static void toggleSnow() {
    cfg.on = !cfg.on;
    saveSettings();
}

// returns false if another program already uses this combination
static bool registerHotkey() {
    UnregisterHotKey(updateWindow, HOTKEY_ID);
    BYTE key = LOBYTE(cfg.hotkey), flags = HIBYTE(cfg.hotkey);
    if (!key || !(flags & (HOTKEYF_CONTROL | HOTKEYF_ALT))) return true;  // need Ctrl or Alt
    UINT mods = MOD_NOREPEAT;
    if (flags & HOTKEYF_SHIFT) mods |= MOD_SHIFT;
    if (flags & HOTKEYF_CONTROL) mods |= MOD_CONTROL;
    if (flags & HOTKEYF_ALT) mods |= MOD_ALT;
    return RegisterHotKey(updateWindow, HOTKEY_ID, mods, key) != 0;
}

static std::wstring hotkeyText() {
    BYTE key = LOBYTE(cfg.hotkey), flags = HIBYTE(cfg.hotkey);
    if (!key || !(flags & (HOTKEYF_CONTROL | HOTKEYF_ALT))) return L"";
    wchar_t name[64] = L"";
    LONG scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16;
    if (flags & HOTKEYF_EXT) scan |= 1 << 24;
    GetKeyNameTextW(scan, name, 64);
    std::wstring t;
    if (flags & HOTKEYF_CONTROL) t += L"Ctrl+";
    if (flags & HOTKEYF_ALT) t += L"Alt+";
    if (flags & HOTKEYF_SHIFT) t += L"Shift+";
    return t + name;
}

static void setUpdate(int state) {
    upState = state;
    KillTimer(updateWindow, STATE_TIMER);
    // green and red buttons go back to normal after 5 seconds
    if (state == UP_LATEST || state == UP_FAIL || state == UP_FILE_BAD) SetTimer(updateWindow, STATE_TIMER, 5000, nullptr);
    if (settingsWnd) InvalidateRect(settingsWnd, nullptr, FALSE);
}

static bool updateBusy() { return upState == UP_CHECKING || upState == UP_LOADING || upState == UP_FILE_WAIT; }

static void startCheck() {
    if (updateBusy()) return;
    setUpdate(UP_CHECKING);
    if (selfTrust < 0) CloseHandle(CreateThread(nullptr, 0, selfThread, nullptr, 0, nullptr));
    if (updating) { silentCheck = false; return; }  // automatic check is running, show its result
    updating = true;
    CloseHandle(CreateThread(nullptr, 0, checkThread, nullptr, 0, nullptr));
}

static void startDownload() {
    setUpdate(UP_LOADING);
    CloseHandle(CreateThread(nullptr, 0, downloadThread, nullptr, 0, nullptr));
}

static void startFile(const std::wstring& path) {
    if (updateBusy()) return;
    chosenFile = path;
    setUpdate(UP_FILE_WAIT);
    CloseHandle(CreateThread(nullptr, 0, fileThread, nullptr, 0, nullptr));
}

static void installNow();

#include "ui.h"

static void reopenSettings() {
    if (!settingsWnd) return;
    DestroyWindow(settingsWnd);
    openSettings();
}

static void showMenu(HWND h) {
    HMENU m = CreatePopupMenu();
    std::wstring onText = std::wstring(tr(L"menu_snow")) + L"\t" + hotkeyText();
    AppendMenuW(m, MF_STRING | (cfg.on ? MF_CHECKED : 0), 1, onText.c_str());
    AppendMenuW(m, MF_STRING, 2, tr(L"menu_settings"));
    AppendMenuW(m, MF_STRING, 5, tr(L"clear"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 7, tr(L"exit"));
    applyMenuTheme();
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(h);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, h, nullptr);
    DestroyMenu(m);
    if (cmd == 1) toggleSnow();
    if (settingsWnd) InvalidateRect(settingsWnd, nullptr, FALSE);
    if (cmd == 2) openSettings();
    if (cmd == 5) {
        EnterCriticalSection(&frameLock);
        onWindows.clear();
        onThings.clear();
        forgetBalls();
        made.clear();
        buckets.clear();
        for (auto& o : overlays) std::fill(o->ground.h.begin(), o->ground.h.end(), 0.0f);
        LeaveCriticalSection(&frameLock);
    }
    if (cmd == 7) PostQuitMessage(0);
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

// first check soon after start, then once a day (the timer looks every half hour)
static void autoCheck(HWND h) {
    SetTimer(h, CHECK_TIMER, 30 * 60 * 1000, nullptr);
    if (!cfg.autoUpdate || updating || updateBusy()) return;
    if (lastCheck && GetTickCount64() - lastCheck < 24ULL * 60 * 60 * 1000) return;
    updating = silentCheck = true;
    CloseHandle(CreateThread(nullptr, 0, checkThread, nullptr, 0, nullptr));
}

static void onChecked(WPARAM result) {
    updating = false;
    if (result != 0) {
        lastCheck = GetTickCount64();
        checkTries = 0;
    }
    if (silentCheck) {
        silentCheck = false;
        if (result == 2) {
            if (toldTag != newTag) {
                toldTag = newTag;
                notifyUpdate();
            }
            if (upState == UP_IDLE) setUpdate(UP_NEW);
        }
        // no internet yet (PC just started): try again in one minute
        if (result == 0) {
            if (++checkTries < 5) SetTimer(updateWindow, CHECK_TIMER, 60000, nullptr);
            else lastCheck = GetTickCount64();
        }
        return;
    }
    failText = L"up_fail_check";
    setUpdate(result == 2 ? UP_NEW : result == 1 ? UP_LATEST : UP_FAIL);
}

// put the new Snow.exe from updateDir in place and start it
static void installNow() {
    if (installUpdate()) {
        CloseHandle(appMutex);  // so the new program can start
        ShellExecuteW(nullptr, L"open", exePath().c_str(), nullptr, exeDir().c_str(), SW_SHOWNORMAL);
        PostQuitMessage(0);
    } else {
        failText = L"up_fail";
        setUpdate(UP_FAIL);
    }
}

static void onDownloaded(WPARAM ok) {
    if (ok) installNow();
    else {
        failText = L"up_fail";
        setUpdate(UP_FAIL);
    }
}

static LRESULT CALLBACK MainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TRAY && (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_LBUTTONUP)) { showMenu(h); return 0; }
    if (msg == WM_CLOSE) { PostQuitMessage(0); return 0; }  // the installer asks us to close
    if (msg == WM_TIMER && wp == CHECK_TIMER) { autoCheck(h); return 0; }
    if (msg == WM_TRAY && LOWORD(lp) == NIN_BALLOONUSERCLICK) {  // click on notification
        if (!updateBusy()) {
            page = 3;
            setUpdate(UP_NEW);
            openSettings();
        }
        return 0;
    }
    if (msg == WM_TIMER && wp == STATE_TIMER) { setUpdate(UP_IDLE); return 0; }
    if (msg == WM_FILE_READY) {
        failText = L"up_not_snow";
        setUpdate(wp ? UP_FILE_READY : UP_FILE_BAD);
        return 0;
    }
    if (msg == WM_SELF_CHECKED) {
        if (settingsWnd) InvalidateRect(settingsWnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_HOTKEY && wp == HOTKEY_ID) {
        toggleSnow();
        if (settingsWnd) InvalidateRect(settingsWnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_TIMER && wp == PICK_TIMER) {
        if (picking) pickStep();
        if (!picking) KillTimer(h, PICK_TIMER);
        return 0;
    }
    if (msg == WM_REOPEN) { reopenSettings(); return 0; }
    // Windows changed light / dark mode
    if (msg == WM_SETTINGCHANGE && lp && !wcscmp((const wchar_t*)lp, L"ImmersiveColorSet") && cfg.theme == 0) {
        reopenSettings();
        return 0;
    }
    if (msg == WM_CHECKED) { onChecked(wp); return 0; }
    if (msg == WM_DOWNLOADED) { onDownloaded(wp); return 0; }
    if (msg == WM_DISPLAYCHANGE || (msg == WM_SETTINGCHANGE && wp == SPI_SETWORKAREA)) rebuild = true;
    if (msg == taskbarCreated && taskbarCreated) Shell_NotifyIconW(NIM_ADD, &nid);  // explorer restarted, add the icon again
    return DefWindowProcW(h, msg, wp, lp);
}

// all snow work happens here, menus and settings live in the main thread
static DWORD WINAPI snowThread(void*) {
    LARGE_INTEGER freq, prev, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);
    ULONGLONG lastTop = 0;
    while (!quitting) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        QueryPerformanceCounter(&now);
        float dt = std::min(0.05f, (float)(now.QuadPart - prev.QuadPart) / freq.QuadPart);
        prev = now;

        if (rebuild) {
            EnterCriticalSection(&frameLock);
            buildOverlays();
            LeaveCriticalSection(&frameLock);
        }
        std::vector<Win> wins;
        if (cfg.on) EnumWindows(EnumProc, (LPARAM)&wins);  // outside the lock, it talks to other windows
        EnterCriticalSection(&frameLock);
        bool drawing = step(dt, wins);
        LeaveCriticalSection(&frameLock);

        if (drawing) {
            if (GetTickCount64() - lastTop > 1000) {
                lastTop = GetTickCount64();
                for (auto& o : overlays)
                    SetWindowPos(o->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
            }
            if (FAILED(DwmFlush())) Sleep(15);  // wait for next monitor frame, this makes it smooth
        } else {
            // full screen or snow is off. Messages wake us, so Windows never thinks we hang
            MsgWaitForMultipleObjectsEx(0, nullptr, cfg.on ? 500 : 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
    }
    overlays.clear();
    return 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    loadLangChoice();
    loadSettings();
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
    nid.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                  GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    lstrcpynW(nid.szTip, tr(L"tray"), 128);
    updateWindow = main;
    InitializeCriticalSection(&frameLock);
    InitializeCriticalSection(&ballLock);
    Shell_NotifyIconW(NIM_ADD, &nid);
    // check for new version a few seconds after start
    SetTimer(main, CHECK_TIMER, 5000, nullptr);
    CloseHandle(CreateThread(nullptr, 0, selfThread, nullptr, 0, nullptr));
    GetCursorPos(&lastMouse);
    startThings();

    registerHotkey();
    CloseHandle(CreateThread(nullptr, 0, hookThread, nullptr, 0, &hookThreadId));
    HANDLE snow = CreateThread(nullptr, 0, snowThread, nullptr, 0, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (settingsWnd) DestroyWindow(settingsWnd);
    quitting = true;
    PostThreadMessageW(hookThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(snow, 3000);
    CloseHandle(snow);
    Shell_NotifyIconW(NIM_DELETE, &nid);
    return 0;
}

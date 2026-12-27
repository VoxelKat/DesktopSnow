#pragma once
// Handmade snowmen, white flag and northern lights. This file is included from main.cpp

struct Made {
    float x, foot, r[3];  // sizes of the three balls, from bottom to top
    HWND on;              // window he stands on, null = desktop or taskbar
    RECT rc;              // where that window was
    unsigned seed;
    bool visible;
    int hits;    // war damage
    bool war;
    float next;  // seconds to the next throw
};
static std::vector<Made> made;
const size_t MAX_MADE = 10;
static float flagTime = 0;  // the snowman gave up
static float aurora = 0;    // seconds of northern lights left
static float skyGlow = 0, skyTime = 0;  // northern lights on New Year's Eve
static bool war = false;    // snowman war
static int manHits = 0;

// 31 December all day and 1 January until 5 in the morning
static bool northernDay() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return (t.wMonth == 12 && t.wDay == 31) || (t.wMonth == 1 && t.wDay == 1 && t.wHour < 5);
}

static void updateSky(float dt) {
    bool day = northernDay();
    if (!day && !cfg.northern) {  // next year it is on again
        cfg.northern = 1;
        saveSettings();
    }
    float want = day && cfg.northern ? 1.0f : 0.0f;
    skyGlow += std::max(-dt / 3, std::min(dt / 3, want - skyGlow));
    skyTime += dt;
}

// the bucket that flies off his head
struct Bucket { float x, y, vx, vy, angle, size, age; };
static std::vector<Bucket> buckets;

static void crumbleMade(const Made& m, std::vector<Flake>& flakes) {
    float y = m.foot;
    for (int p = 0; p < 3; p++) {
        y -= m.r[p] * 0.8f;
        for (int n = 0; n < (int)(m.r[p] * 3); n++)
            addLoose(flakes, m.x + rnd(-m.r[p], m.r[p]), y + rnd(-m.r[p], m.r[p]), rnd(-80, 80), rnd(-90, 20));
        y -= m.r[p] * 0.8f;
    }
}

static void updateBuckets(float dt) {
    for (size_t i = 0; i < buckets.size();) {
        Bucket& k = buckets[i];
        k.age += dt;
        k.vy += 250 * dt;
        k.x += k.vx * dt;
        k.y += k.vy * dt;
        k.angle += (k.vx > 0 ? 900 : -900) * dt;
        if (k.age > 6) buckets.erase(buckets.begin() + i);  // long gone from the screen
        else i++;
    }
}

// is this point on the body of a handmade snowman? returns his number or -1
static int madeAt(float x, float y, float r, unsigned skip) {
    for (int i = 0; i < (int)made.size(); i++) {
        const Made& m = made[i];
        if (!m.visible || m.seed == skip) continue;
        float cy = m.foot - m.r[0] * 0.85f;
        for (int p = 0; p < 3; p++) {
            if (p) cy -= (m.r[p - 1] + m.r[p]) * 0.75f;
            if (std::hypot(x - m.x, y - cy) <= m.r[p] + r) return i;
        }
    }
    return -1;
}

static void breakMade(int i, float vx, std::vector<Flake>& flakes) {
    const Made& m = made[i];
    float h = std::max(7.0f, m.r[2]);
    float top = m.foot - m.r[0] * 1.6f - m.r[1] * 1.5f - m.r[2] * 0.75f;  // about the head
    float side = std::fabs(vx) > 30 ? (vx > 0 ? 1.0f : -1.0f) : (rand() % 2 ? 1.0f : -1.0f);
    buckets.push_back({ m.x, top - h, side * 1500, -520, 0, h, 0 });
    crumbleMade(m, flakes);
    made.erase(made.begin() + i);
}

// a thrown snowball breaks him, the bucket flies on the way the ball was going
static bool hitMade(float x, float y, float r, float vx, std::vector<Flake>& flakes) {
    int i = madeAt(x, y, r, 0);
    if (i >= 0) breakMade(i, vx, flakes);
    return i >= 0;
}

// he falls apart if his window moves or closes. Other easter eggs do not touch him
// flakesAt gives the flake list of the screen where x is
static void updateMade(const std::function<std::vector<Flake>&(float)>& flakesAt, const std::vector<Win>& wins) {
    for (size_t i = 0; i < made.size();) {
        Made& m = made[i];
        POINT middle = { (LONG)m.x, (LONG)(m.foot - m.r[0]) };
        bool found = m.on == nullptr, covered = false;
        for (const Win& w : wins) {
            if (w.hwnd == m.on) {
                found = !w.full && std::abs(w.rc.left - m.rc.left) <= 2 && std::abs(w.rc.top - m.rc.top) <= 2 &&
                        m.x < w.rc.right;
                break;  // windows behind his window do not cover him
            }
            if (PtInRect(&w.rc, middle)) covered = true;
        }
        m.visible = !covered;
        if (found) { i++; continue; }
        crumbleMade(m, flakesAt(m.x));
        made.erase(made.begin() + i);
    }
}

// x, y = middle of the bucket
static void drawBucket(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float x, float y, float h) {
    for (int n = 0; n < (int)(h * 1.1f); n++) {
        float w = h * (0.55f + 0.3f * n / (h * 1.1f)), yy = y - h * 0.55f + n;
        b->SetColor(rgb(n < 2 || n > h * 0.9f ? 0x8A3B32 : 0xB5524A));
        dc->DrawLine(D2D1::Point2F(x - w, yy), D2D1::Point2F(x + w, yy), b, 1.5f);
    }
}

// looks different from the other snowman: lumpy, a bucket, a smile and no scarf
static void drawMade(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float left, float top) {
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    for (const Made& m : made) {
        if (!m.visible) continue;
        float x = m.x - left, y = m.foot - top;
        auto dot = [&](float cx, float cy, float r, unsigned c) {
            b->SetColor(rgb(c));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), b);
        };
        float cy[3];
        cy[0] = y - m.r[0] * 0.85f;
        cy[1] = cy[0] - (m.r[0] + m.r[1]) * 0.75f;
        cy[2] = cy[1] - (m.r[1] + m.r[2]) * 0.75f;
        float body = m.r[1];
        b->SetColor(rgb(0x6B4A2E));  // twig arms
        for (float side = -1; side <= 1; side += 2) {
            D2D1_POINT_2F a = D2D1::Point2F(x + side * body * 0.8f, cy[1]);
            D2D1_POINT_2F e = D2D1::Point2F(x + side * body * 2.1f, cy[1] - body * 0.9f);
            dc->DrawLine(a, e, b, 2.2f);
            dc->DrawLine(D2D1::Point2F((a.x + e.x * 2) / 3, (a.y + e.y * 2) / 3), D2D1::Point2F(e.x, e.y + body * 0.3f), b, 1.5f);
        }
        for (int p = 0; p < 3; p++) {
            float r = m.r[p];
            for (int n = 0; n < 9; n++) {  // lumps on the edge
                float a = n * 0.698f + noise((float)n, m.seed + p);
                dot(x + std::cos(a) * r * 0.75f, cy[p] + std::sin(a) * r * 0.75f, r * (0.25f + 0.15f * noise((float)n, m.seed + p + 5)), 0xDCE8F8);
            }
            dot(x, cy[p], r * 0.95f, 0xE9F1FC);
            dot(x - r * 0.18f, cy[p] - r * 0.2f, r * 0.7f, 0xFDFEFF);
        }
        float h = std::max(7.0f, m.r[2]), hy = cy[2];
        dot(x - h * 0.35f, hy - h * 0.2f, h * 0.14f, 0x3A3A40);
        dot(x + h * 0.35f, hy - h * 0.2f, h * 0.14f, 0x3A3A40);
        for (int n = -2; n <= 2; n++) dot(x + n * h * 0.2f, hy + h * (0.5f - 0.05f * n * n), h * 0.08f, 0x3A3A40);
        b->SetColor(rgb(0xFF8A1F));
        dc->DrawLine(D2D1::Point2F(x, hy + h * 0.1f), D2D1::Point2F(x + h * 1.15f, hy + h * 0.25f), b, h * 0.24f);
        drawBucket(dc, b, x, hy - h * 1.1f, h);
    }
    for (const Bucket& k : buckets) {
        dc->SetTransform(D2D1::Matrix3x2F::Rotation(k.angle) * D2D1::Matrix3x2F::Translation(k.x - left, k.y - top));
        drawBucket(dc, b, 0, 0, k.size);
    }
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
}

static void drawFlag(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float left, float top) {
    if (flagTime <= 0 || !snowman.alive || !snowman.visible) return;
    float k = snowman.scale, x = snowman.x - left + 31 * k, y = snowman.shownY - top - 62 * k;
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    b->SetColor(rgb(0x7A5230));
    dc->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x, y - 46 * k), b, 2.5f * k);
    for (int i = 0; i < 26; i++) {
        float wave = std::sin(flagTime * 6 - i * 0.35f) * 3 * k * i / 26.0f;
        b->SetColor(rgb(0xFFFFFF));
        dc->DrawLine(D2D1::Point2F(x + i * k, y - 46 * k + wave), D2D1::Point2F(x + i * k, y - 28 * k + wave), b, 1.6f * k);
    }
}

static void drawAurora(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float width, float height) {
    float fade = skyGlow * 0.85f, time = skyTime;
    if (aurora > 0) fade = std::max(fade, std::min(1.0f, std::min(aurora / 4, (30 - aurora) / 3)));
    if (fade <= 0) return;
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    const unsigned colors[3] = { 0x3CFFA0, 0x45D0FF, 0xB86BFF };
    for (int band = 0; band < 3; band++)
        for (float x = 0; x < width; x += 12) {
            float y = height * (0.02f + 0.06f * band) + std::sin(x * 0.006f + time * (0.7f + band * 0.3f)) * height * 0.04f;
            float len = height * (0.08f + 0.14f * noise(x / 70 + time * 0.6f, 100 + band));
            for (int part = 0; part < 4; part++) {
                b->SetColor(rgb(colors[band], fade * (0.13f - 0.03f * part)));
                dc->FillRectangle(D2D1::RectF(x, y + len * part / 4, x + 12, y + len * (part + 1) / 4), b);
            }
        }
}

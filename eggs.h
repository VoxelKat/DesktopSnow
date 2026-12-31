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

// New Year: a sleigh flies over the screen and drops a gift. Take it with the left button
// and throw it (or drop it from high), when it breaks the fireworks start
struct Sleigh { bool on, dropped; float x, y, speed, dropX, end, k, time; };
struct Gift {
    bool alive, held, chute, thrown;
    float x, y, vx, vy, angle, k, grabX, grabY, time;
};
static Sleigh sleigh = {};
static Gift gift = {};
const float GIFT_HALF = 18.0f;    // half of the box size
const float GIFT_BREAK = 500.0f;  // a harder hit than this opens it

// every PC gets its own colors, they are picked once and saved
static void newGift(float x, float y, float k) {
    if (!cfg.giftColor) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        cfg.giftColor = 1 + (int)(now.QuadPart % 100000);
        saveSettings();
    }
    gift = {};
    gift.alive = true;
    gift.x = x;
    gift.y = y;
    gift.k = k;
}

// the gift already lies at the bottom of the screen
static void placeGift(const RECT& work, float k) {
    float w = (float)(work.right - work.left);
    newGift(work.left + rnd(0.2f, 0.8f) * w, work.bottom - GIFT_HALF * k - 2, k);
}

static void startSleigh(const RECT& area, float k) {
    float w = (float)(area.right - area.left), h = (float)(area.bottom - area.top);
    sleigh = { true, false, area.left - 60 * k, area.top + h * 0.2f, (w + 320 * k) / 7, area.left + w * rnd(0.35f, 0.65f),
               area.right + 260 * k, k, 0 };
}

static void updateSleigh(float dt) {
    if (!sleigh.on) return;
    sleigh.time += dt;
    sleigh.x += sleigh.speed * dt;
    if (!sleigh.dropped && sleigh.x >= sleigh.dropX) {
        sleigh.dropped = true;
        newGift(sleigh.x, sleigh.y + 25 * sleigh.k, sleigh.k);
        gift.chute = true;
    }
    if (sleigh.x > sleigh.end) sleigh.on = false;
}

static void openGift(const RECT& area) {
    const unsigned colors[4] = { 0xFF4D4D, 0xFFE433, 0x52D866, 0x45D0FF };
    for (int i = 0; i < 3; i++) explode(gift.x, gift.y, colors[rand() % 4]);
    float h = (float)(area.bottom - area.top);
    for (int i = 0; i < 6; i++)
        launchRocket(gift.x + rnd(-250, 250), gift.y, area.top + h * rnd(0.1f, 0.4f), colors[i % 4]);
    gift.alive = gift.held = false;
}

// button = left button is down on something of ours. returns true when the gift breaks
static bool updateGift(float dt, const std::vector<Surface*>& surfaces, const RECT& area, POINT from, POINT mouse, bool button) {
    static bool was = false;
    bool pressed = button && !was;
    was = button;
    if (!gift.alive || dt <= 0) return false;
    Gift& g = gift;
    float r = GIFT_HALF * g.k;
    g.time += dt;
    if (pressed && std::hypot(mouse.x - g.x, mouse.y - g.y) <= r + 12) {
        g.held = true;
        g.chute = false;
        g.grabX = g.x - mouse.x;
        g.grabY = g.y - mouse.y;
        g.vx = g.vy = 0;
    }
    if (g.held) {
        if (button) {
            float part = std::min(1.0f, dt * 18);  // speed of the hand, for the throw
            g.vx += ((mouse.x - from.x) / dt - g.vx) * part;
            g.vy += ((mouse.y - from.y) / dt - g.vy) * part;
            g.x = mouse.x + g.grabX;
            g.y = mouse.y + g.grabY;
            return false;
        }
        g.held = false;
        g.thrown = true;
        g.vx = std::max(-3000.0f, std::min(3000.0f, g.vx));
        g.vy = std::max(-3000.0f, std::min(3000.0f, g.vy));
    }

    float oldY = g.y;
    g.vy += 900 * dt;
    if (g.chute) {  // it comes down slowly from the sleigh
        g.vy = std::min(g.vy, 130.0f);
        g.x += std::sin(g.time * 1.7f) * 25 * dt;
    }
    g.x += g.vx * dt;
    g.y += g.vy * dt;

    // sides and top of the screen
    if (g.x < area.left + r || g.x > area.right - r) {
        if (g.thrown && std::fabs(g.vx) > GIFT_BREAK) { openGift(area); return true; }
        g.x = std::max(area.left + r, std::min(area.right - r, g.x));
        g.vx *= -0.3f;
    }
    if (g.y < area.top + r && g.vy < 0) g.vy *= -0.3f;

    bool landed = false;
    if (g.vy > 0) {
        float level = (float)area.bottom - 1;
        for (const Surface* s : surfaces) {
            int c = (int)((g.x - s->left) / CELL);
            if (c < 0 || c >= (int)s->h.size() || !s->open[c]) continue;
            float l = s->yAt(c) - s->h[c];
            if (oldY + r <= s->yAt(c) + r * 0.9f && g.y + r >= l && l < level) level = l;
        }
        if (g.y + r >= level) {
            if (g.thrown && std::hypot(g.vx, g.vy) > GIFT_BREAK) { openGift(area); return true; }
            g.y = level - r;
            g.vy = 0;
            g.vx *= std::max(0.0f, 1 - 5.0f * dt);
            if (std::fabs(g.vx) < 4) g.vx = 0;
            g.chute = g.thrown = false;
            landed = true;
        }
    }
    if (landed) g.angle *= std::max(0.0f, 1 - 8 * dt);
    else g.angle += g.vx * dt * 0.4f;
    return false;
}

static void drawSleigh(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float left, float top) {
    if (!sleigh.on) return;
    float k = sleigh.k, x = sleigh.x - left, y = sleigh.y - top + std::sin(sleigh.time * 3) * 6 * k;
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    auto at = [&](float dx, float dy) { return D2D1::Point2F(x + dx * k, y + dy * k); };
    auto dot = [&](float dx, float dy, float rx, float ry, unsigned c, float a = 1) {
        b->SetColor(rgb(c, a));
        dc->FillEllipse(D2D1::Ellipse(at(dx, dy), rx * k, ry * k), b);
    };
    auto line = [&](float x1, float y1, float x2, float y2, float wide, unsigned c) {
        b->SetColor(rgb(c));
        dc->DrawLine(at(x1, y1), at(x2, y2), b, wide * k);
    };
    for (int i = 0; i < 40; i++) {  // golden dust behind
        float t = std::fmod(i * 0.137f + sleigh.time * 1.3f, 1.0f);
        dot(-50 - t * 190, 16 + std::sin(i * 2.3f) * 16 * t, 2.6f * (1 - t), 2.6f * (1 - t), 0xFFE08A, 1 - t);
    }
    line(20, 4, 175, -2, 1.5f, 0xC9A04E);  // reins
    for (int n = 0; n < 2; n++) {  // two reindeer
        float dx = 90 + n * 70.0f, run = std::sin(sleigh.time * 11 + n * 2) * 9;
        line(dx - 14, 8, dx - 20 - run, 27, 3.5f, 0x7A5230);
        line(dx - 9, 8, dx - 9 + run, 28, 3.5f, 0x6B4628);
        line(dx + 10, 8, dx + 10 - run, 28, 3.5f, 0x7A5230);
        line(dx + 15, 8, dx + 21 + run, 26, 3.5f, 0x6B4628);
        dot(dx, 4, 21, 10, 0x9A6A3C);
        line(dx + 14, 0, dx + 24, -13, 7, 0x9A6A3C);
        dot(dx + 28, -15, 9, 6.5f, 0x9A6A3C);
        line(dx + 24, -20, dx + 20, -33, 2, 0xD9C29A);  // antlers
        line(dx + 22, -26, dx + 28, -31, 2, 0xD9C29A);
        line(dx + 21, -30, dx + 15, -35, 2, 0xD9C29A);
        dot(dx + 30, -17, 1.4f, 1.4f, 0x201810);
        dot(dx + 37, -14, 2.6f, 2.6f, n == 1 ? 0xFF3030 : 0x3A2418);
    }
    dot(-26, -8, 15, 14, 0x8A5A2A);  // bag with gifts
    dot(0, -14, 11, 15, 0xC62828);   // the old man
    dot(2, -30, 8, 8, 0xF2C6A0);
    dot(5, -24, 8, 7, 0xFFFFFF);
    line(-6, -36, 9, -36, 4, 0xFFFFFF);
    line(1, -38, -10, -46, 6, 0xC62828);
    dot(-11, -46, 3.2f, 3.2f, 0xFFFFFF);
    b->SetColor(rgb(0xB3202A));  // the sleigh
    dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x - 42 * k, y - 8 * k, x + 26 * k, y + 18 * k), 11 * k, 11 * k), b);
    line(-38, -3, 22, -3, 3, 0xFFD24A);
    line(-28, 17, -28, 28, 3, 0xD9B45A);
    line(10, 17, 10, 28, 3, 0xD9B45A);
    line(-44, 28, 28, 28, 3.5f, 0xFFD24A);
    line(28, 28, 38, 18, 3.5f, 0xFFD24A);
}

static void drawGift(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float left, float top) {
    if (!gift.alive) return;
    float k = gift.k, x = gift.x - left, y = gift.y - top, r = GIFT_HALF * k;
    if (gift.chute) {  // small parachute
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        b->SetColor(rgb(0xD0D8E8));
        for (int i = -1; i <= 1; i++)
            dc->DrawLine(D2D1::Point2F(x, y - r), D2D1::Point2F(x + i * 30 * k, y - 58 * k), b, 1.2f * k);
        for (int i = -2; i <= 2; i++) {
            b->SetColor(rgb(i % 2 ? 0xFFFFFF : 0xE53935));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + i * 14 * k, y - 62 * k + i * i * 2.5f * k), 11 * k, 9 * k), b);
        }
    }
    dc->SetTransform(D2D1::Matrix3x2F::Rotation(gift.angle) * D2D1::Matrix3x2F::Translation(x, y));
    auto box = [&](float l, float t, float rr, float bt, unsigned c) {
        b->SetColor(rgb(c));
        dc->FillRectangle(D2D1::RectF(l, t, rr, bt), b);
    };
    const unsigned boxes[7] = { 0xE53935, 0x2E9E5B, 0x2F6BE0, 0x8E44C8, 0xF57C1F, 0xE8559A, 0x1FA8A0 };
    const unsigned ribbons[4] = { 0xFFD24A, 0xFFFFFF, 0xC3D0E2, 0x9BF0FF };
    unsigned main = boxes[cfg.giftColor % 7], ribbon = ribbons[cfg.giftColor / 7 % 4];
    box(-r, -r * 0.7f, r, r, main);                                               // box
    box(-r * 1.12f, -r, r * 1.12f, -r * 0.55f, mix(main, 0xFFFFFF, 0.15f));       // lid
    box(-r * 0.18f, -r, r * 0.18f, r, ribbon);                                    // ribbon
    box(-r, r * 0.05f, r, r * 0.35f, ribbon);
    b->SetColor(rgb(ribbon));  // bow
    for (float side = -1; side <= 1; side += 2)
        dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(side * r * 0.38f, -r * 1.22f), r * 0.36f, r * 0.24f), b, 3 * k);
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
}

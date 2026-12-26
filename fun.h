#pragma once
// Colors, snowman and fireworks. This file is included from main.cpp

static const unsigned RAINBOW[7] = { 0xFF4D4D, 0xFF9A33, 0xFFE433, 0x52D866, 0x45D0FF, 0x5B78FF, 0xB86BFF };

static D2D1_COLOR_F rgb(unsigned c, float a = 1.0f) { return D2D1::ColorF(c, a); }

static unsigned mix(unsigned a, unsigned b, float t) {
    unsigned out = 0;
    for (int s = 0; s <= 16; s += 8) {
        float v = ((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t;
        out |= (unsigned)v << s;
    }
    return out;
}

// bright random color for fireworks and the scarf
static unsigned brightColor() {
    unsigned c = RAINBOW[rand() % 7];
    return rand() % 4 == 0 ? mix(c, 0xFF66CC, 0.6f) : c;
}

struct Snowman {
    bool alive = false, armed = false;  // armed = the mouse already was away from him
    HMONITOR mon = nullptr;
    float x = 0, foot = 0, shownY = 0, scale = 1;
    unsigned scarf = 0xFF4D4D;
    bool visible = true;
};
static Snowman snowman;

struct Scarf { float x, y, vx, vy, angle, age; unsigned color; bool alive; };
static Scarf scarf = {};

struct Rocket { float x, y, vy, targetY; unsigned color; };
struct Spark { float x, y, vx, vy, age, life; unsigned color; };
static std::vector<Rocket> rockets;
static std::vector<Spark> sparks;

static void launchRocket(float x, float fromY, float targetY, unsigned color) {
    float height = std::max(50.0f, fromY - targetY);
    rockets.push_back({ x, fromY, -std::sqrt(2 * 420.0f * height), targetY, color });
}

static void explode(float x, float y, unsigned color) {
    if (sparks.size() > 5000) return;
    float power = rnd(220, 380);
    for (int i = 0; i < 140; i++) {
        float a = rnd(0, 6.2832f), v = power * std::sqrt(rnd(0.05f, 1.0f));
        unsigned c = i % 6 == 0 ? mix(color, 0xFFFFFF, 0.7f) : color;
        sparks.push_back({ x, y, std::cos(a) * v, std::sin(a) * v, 0, rnd(1.1f, 2.2f), c });
    }
}

static void updateFireworks(float dt) {
    for (size_t i = 0; i < rockets.size();) {
        Rocket& r = rockets[i];
        r.vy += 420 * dt;
        r.y += r.vy * dt;
        if (rnd(0, 1) < dt * 60) sparks.push_back({ r.x + rnd(-2, 2), r.y, rnd(-20, 20), rnd(20, 80), 0, 0.35f, 0xFFD080 });
        if (r.y <= r.targetY || r.vy >= 0) {
            explode(r.x, r.y, r.color);
            rockets.erase(rockets.begin() + i);
        } else i++;
    }
    size_t kept = 0;
    for (size_t i = 0; i < sparks.size(); i++) {
        Spark s = sparks[i];
        s.age += dt;
        if (s.age >= s.life) continue;
        s.vx *= std::max(0.0f, 1 - 1.6f * dt);
        s.vy = s.vy * std::max(0.0f, 1 - 1.6f * dt) + 140 * dt;
        s.x += s.vx * dt;
        s.y += s.vy * dt;
        sparks[kept++] = s;
    }
    sparks.resize(kept);
}

static void drawFireworks(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float left, float top) {
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    for (const Rocket& r : rockets) {
        brush->SetColor(rgb(mix(r.color, 0xFFFFFF, 0.5f)));
        dc->DrawLine(D2D1::Point2F(r.x - left, r.y - top), D2D1::Point2F(r.x - left, r.y - top + 14), brush, 3);
    }
    for (const Spark& s : sparks) {
        float fade = 1 - s.age / s.life;
        D2D1_POINT_2F head = D2D1::Point2F(s.x - left, s.y - top);
        D2D1_POINT_2F tail = D2D1::Point2F(head.x - s.vx * 0.04f, head.y - s.vy * 0.04f);
        brush->SetColor(rgb(s.color, fade));
        dc->DrawLine(tail, head, brush, 2.4f);
        brush->SetColor(rgb(s.color, fade * 0.25f));
        dc->FillEllipse(D2D1::Ellipse(head, 4.5f, 4.5f), brush);
    }
}

// parts of the body: how high above the feet and how big (before scale)
static const float BODY[3][2] = { { 20, 22 }, { 49, 16 }, { 73, 12 } };

static bool touchesSnowman(float x, float y, float r) {
    if (!snowman.alive || !snowman.visible) return false;
    for (const auto& part : BODY)
        if (std::hypot(x - snowman.x, y - (snowman.shownY - part[0] * snowman.scale)) < part[1] * snowman.scale + r) return true;
    return false;
}

static void crumbleSnowman(std::vector<Flake>& flakes) {
    for (const auto& part : BODY) {
        float cy = snowman.shownY - part[0] * snowman.scale, r = part[1] * snowman.scale;
        for (int i = 0; i < (int)(part[1] * 6); i++) {
            float a = rnd(0, 6.2832f), d = r * std::sqrt(rnd(0, 1));
            addLoose(flakes, snowman.x + std::cos(a) * d, cy + std::sin(a) * d, std::cos(a) * rnd(20, 160), std::sin(a) * rnd(20, 160) - 90);
        }
    }
    scarf = { snowman.x, snowman.shownY - 61 * snowman.scale, rnd(0, 1) < 0.5f ? -160.0f : 160.0f, -170, 0, 0, snowman.scarf, true };
    snowman.alive = false;
}

// the scarf flies away with the wind
static void updateScarf(float dt) {
    if (!scarf.alive) return;
    scarf.age += dt;
    scarf.vx *= 1 + 0.9f * dt;
    scarf.vy -= 40 * dt;
    scarf.x += scarf.vx * dt;
    scarf.y += scarf.vy * dt + std::sin(scarf.age * 9) * 40 * dt;
    scarf.angle = std::sin(scarf.age * 7) * 25;
    if (scarf.age > 6) scarf.alive = false;
}

static void drawScarfShape(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k, unsigned color) {
    b->SetColor(rgb(color));
    dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(-13 * k, -4 * k, 13 * k, 4 * k), 3 * k, 3 * k), b);
    dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(4 * k, 0, 11 * k, 20 * k), 2 * k, 2 * k), b);
    b->SetColor(rgb(mix(color, 0xFFFFFF, 0.55f)));
    dc->FillRectangle(D2D1::RectF(4 * k, 11 * k, 11 * k, 14 * k), b);
    dc->FillRectangle(D2D1::RectF(-4 * k, -4 * k, 0, 4 * k), b);
}

static void drawSnowman(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float left, float top) {
    float k = snowman.scale;
    if (snowman.alive && snowman.visible) {
        float x = snowman.x - left, y = snowman.shownY - top;
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        auto at = [&](float dx, float up) { return D2D1::Point2F(x + dx * k, y - up * k); };
        auto dot = [&](float dx, float up, float r, unsigned c) {
            b->SetColor(rgb(c));
            dc->FillEllipse(D2D1::Ellipse(at(dx, up), r * k, r * k), b);
        };
        b->SetColor(rgb(0x7A5230));  // arms
        dc->DrawLine(at(-13, 50), at(-31, 64), b, 2.5f * k);
        dc->DrawLine(at(-26, 60), at(-32, 56), b, 1.8f * k);
        dc->DrawLine(at(13, 50), at(31, 62), b, 2.5f * k);
        dc->DrawLine(at(26, 58), at(33, 55), b, 1.8f * k);
        for (const auto& part : BODY) {
            dot(0, part[0], part[1] + 1.2f, 0xB8CCE8);
            dot(0, part[0], part[1], 0xF4F8FF);
            dot(-part[1] * 0.2f, part[0] + part[1] * 0.2f, part[1] * 0.65f, 0xFFFFFF);
        }
        dot(-4.5f, 76, 1.9f, 0x202028);
        dot(4.5f, 76, 1.9f, 0x202028);
        dot(0, 53, 2.1f, 0x202028);
        dot(0, 45, 2.1f, 0x202028);
        b->SetColor(rgb(0xFF8A1F));  // carrot nose
        dc->DrawLine(at(0, 71.5f), at(13, 69.5f), b, 3.2f * k);
        b->SetColor(rgb(0x2A2A34));  // hat
        dc->FillRectangle(D2D1::RectF(x - 12 * k, y - 85 * k, x + 12 * k, y - 82 * k), b);
        dc->FillRectangle(D2D1::RectF(x - 8 * k, y - 97 * k, x + 8 * k, y - 84 * k), b);
        dc->SetTransform(D2D1::Matrix3x2F::Translation(x, y - 61 * k));
        drawScarfShape(dc, b, k, snowman.scarf);
    }
    if (scarf.alive) {
        dc->SetTransform(D2D1::Matrix3x2F::Rotation(scarf.angle) * D2D1::Matrix3x2F::Translation(scarf.x - left, scarf.y - top));
        drawScarfShape(dc, b, k, scarf.color);
    }
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
}

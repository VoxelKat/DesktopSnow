#pragma once
// Snowballs. Middle button: push a ball, it rolls on the snow and never leaves it. Left button: take a ball and throw it
// This file is included from main.cpp

// The overlay lets clicks go through, so a mouse hook catches clicks on snowballs.
// Without it the desktop would start a selection box under the ball
static CRITICAL_SECTION ballLock;
struct Circle { float x, y, r; };
static std::vector<Circle> ballSpots;  // where the balls are now, for the hook
static std::atomic<bool> nearForPush(false), midDown(false), leftGrab(false);
static DWORD hookThreadId = 0;

static bool onBall(POINT p) {
    bool hit = false;
    EnterCriticalSection(&ballLock);
    for (const Circle& c : ballSpots)
        if (std::hypot(p.x - c.x, p.y - c.y) <= c.r + 4) hit = true;
    LeaveCriticalSection(&ballLock);
    return hit;
}

static LRESULT CALLBACK MouseHook(int code, WPARAM wp, LPARAM lp) {
    static bool eatMiddle = false;
    if (code == HC_ACTION) {
        POINT p = ((MSLLHOOKSTRUCT*)lp)->pt;
        if (wp == WM_LBUTTONDOWN) {
            leftGrab = onBall(p);
            if (leftGrab) return 1;
        }
        if (wp == WM_LBUTTONUP && leftGrab) { leftGrab = false; return 1; }
        if (wp == WM_MBUTTONDOWN) {
            midDown = true;
            // only near snow we hide the click, so middle click still works everywhere else
            eatMiddle = nearForPush || onBall(p);
            if (eatMiddle) return 1;
        }
        if (wp == WM_MBUTTONUP) {
            midDown = false;
            if (eatMiddle) { eatMiddle = false; return 1; }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

static DWORD WINAPI hookThread(void*) {
    HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, MouseHook, GetModuleHandleW(nullptr), 0);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    if (hook) UnhookWindowsHookEx(hook);
    return 0;
}

// only balls that we can see, so a full screen app gets all its clicks
static void publishBalls(const std::vector<Overlay*>& active) {
    EnterCriticalSection(&ballLock);
    ballSpots.clear();
    for (const Ball& b : balls)
        for (const Overlay* o : active)
            if (b.x >= o->area.left && b.x < o->area.right) ballSpots.push_back({ b.x, b.y, b.r });
    LeaveCriticalSection(&ballLock);
}

static void forgetBalls() {
    balls.clear();
    holding = grabbing = false;
    inHand.r = 0;
    nearForPush = false;
    publishBalls({});
}

// ball falls apart into fast flakes, like snow from a moved window
static void crumble(const std::vector<Overlay*>& active, const Ball& b) {
    for (Overlay* o : active) {
        if (b.x < o->area.left - b.r || b.x > o->area.right + b.r) continue;
        for (int i = 0; i < (int)(b.r * 3); i++) {
            float a = rnd(0, 6.28f), d = rnd(0, b.r);
            addLoose(o->flakes, b.x + std::cos(a) * d, b.y + std::sin(a) * d,
                     std::cos(a) * rnd(10, 90) + b.vx * 0.12f, std::sin(a) * rnd(10, 70));
        }
        return;
    }
}

// is there snow near this point, so we can start a ball?
static bool nearSnow(const std::vector<Surface*>& surfaces, float x, float y) {
    for (const Surface* s : surfaces) {
        int a = std::max(0, (int)((x - 24 - s->left) / CELL));
        int e = std::min((int)s->h.size() - 1, (int)((x + 24 - s->left) / CELL));
        for (int i = a; i <= e; i++)
            if (s->open[i] && s->h[i] >= 1.0f && y >= s->yAt(i) - s->h[i] - 18 && y <= s->yAt(i) + 3) return true;
    }
    return false;
}

// take snow from under the ball, the ball gets bigger
static void collect(const std::vector<Surface*>& surfaces, Ball& b) {
    for (Surface* s : surfaces) {
        int a = std::max(0, (int)((b.x - b.r - s->left) / CELL));
        int e = std::min((int)s->h.size() - 1, (int)((b.x + b.r - s->left) / CELL) + 1);
        for (int i = a; i <= e; i++) {
            if (!s->open[i] || s->h[i] < 0.2f) continue;
            if (b.y + b.r + 16 < s->yAt(i) - s->h[i] || b.y - b.r > s->yAt(i) + 8) continue;
            float d = std::fabs(s->left + i * CELL - b.x) / (b.r + CELL);
            if (d >= 1) continue;
            float amount = s->h[i] * (1 - d * d);
            s->h[i] -= amount;
            b.r = std::min(36.0f, std::sqrt(b.r * b.r + amount * CELL / 3.0f));
        }
    }
}

const float FOOT = 0.85f;       // bottom of the lumpy ball, part of radius
const float BREAK_SPEED = 620;  // faster hit breaks the ball
const float REST_LIFE = 60;     // seconds a ball lies before it falls apart
const size_t MAX_BALLS = 30;

// returns false when the ball is broken
static bool moveBall(Ball& b, float dt, const std::vector<Overlay*>& active, const std::vector<Surface*>& surfaces,
                     const std::vector<Win>& wins) {
    Overlay* o = nullptr;
    for (Overlay* a : active)
        if (b.x >= a->area.left && b.x < a->area.right) o = a;
    if (!o) {
        for (auto& a : overlays)
            if (b.x >= a->area.left && b.x < a->area.right) return true;  // full screen app there, wait
        if (std::hypot(b.vx, b.vy) > BREAK_SPEED) return false;           // hit the side of the screen
        for (Overlay* a : active) {
            if (std::fabs(b.x - a->area.left) < 120) { b.x = (float)a->area.left + 1; b.vx = std::fabs(b.vx) * 0.3f; return true; }
            if (std::fabs(b.x - a->area.right) < 120) { b.x = (float)a->area.right - 1; b.vx = -std::fabs(b.vx) * 0.3f; return true; }
        }
        return false;
    }

    if (b.resting) {
        b.rest += dt;
        if (b.rest > REST_LIFE) return false;
    }
    float oldX = b.x, oldY = b.y;
    b.vy += 900 * dt;
    b.x += b.vx * dt;
    b.y += b.vy * dt;
    b.angle += (b.x - oldX) / b.r;

    bool landed = false;
    float foot = b.r * FOOT;
    if (b.vy > 0) {
        float best = 1e9f, heat = -1;
        for (const Surface* s : surfaces) {
            int c = (int)((b.x - s->left) / CELL);
            if (c < 0 || c >= (int)s->h.size() || !s->open[c]) continue;
            float level = s->yAt(c) - s->h[c];
            // was above this place (or a little inside the snow) and now it is at it or below
            if (oldY + foot <= s->yAt(c) + b.r * 0.9f && b.y + foot >= level && level < best) {
                best = level;
                heat = s->heat;
            }
        }
        best = std::min(best, (float)o->area.bottom - 1);
        if (b.y + foot >= best) {
            if (b.vy > BREAK_SPEED || heat > 2) return false;  // too hard, or hot wire
            b.y = best - foot;
            b.vy = 0;
            b.vx *= std::max(0.0f, 1 - 4.0f * dt);
            if (std::fabs(b.vx) < 4) b.vx = 0;
            landed = true;
        }
    }
    b.resting = landed && b.vx == 0;

    if (!landed)  // sides and bottom of windows, only when it comes from outside
        for (const Win& w : wins) {
            auto touch = [&](float x, float y) {
                float cx = std::max((float)w.rc.left, std::min((float)w.rc.right, x));
                float cy = std::max((float)w.rc.top, std::min((float)w.rc.bottom, y));
                return std::hypot(x - cx, y - cy) < b.r * 0.8f;
            };
            if (w.full || w.popup || !touch(b.x, b.y) || touch(oldX, oldY)) continue;
            if (std::hypot(b.vx, b.vy) > BREAK_SPEED) return false;
            b.x = oldX;
            b.y = oldY;
            b.vx *= -0.3f;
            b.vy *= 0.3f;
            break;
        }

    if (snowman.alive && snowman.mon == o->mon && std::hypot(b.vx, b.vy) > 200 && touchesSnowman(b.x, b.y, b.r)) {  // easter egg
        float sx = snowman.x;
        crumbleSnowman(o->flakes);
        launchRocket(sx, snowman.shownY - 50 * snowman.scale, o->area.top + (o->area.bottom - o->area.top) * rnd(0.12f, 0.25f), brightColor());
        return false;
    }
    return true;
}

// height of the snow (or the thing) right under the ball, false if there is nothing
static bool groundUnder(const std::vector<Surface*>& surfaces, const Ball& b, float& level) {
    float best = 1e9f, foot = b.y + b.r * FOOT;
    for (const Surface* s : surfaces) {
        int c = (int)((b.x - s->left) / CELL);
        if (c < 0 || c >= (int)s->h.size() || !s->open[c]) continue;
        float l = s->yAt(c) - s->h[c], far_ = std::fabs(l - foot);
        if (far_ < b.r + 14 && far_ < best) {
            best = far_;
            level = l;
        }
    }
    return best < 1e9f;
}

static unsigned pushed = 0;  // seed of the ball we roll now, 0 = none

// one small step of the mouse while the middle button is down
static void push(const std::vector<Surface*>& surfaces, float x, float y, float dx) {
    Ball* b = nullptr;
    for (Ball& it : balls)  // keep the same ball while the mouse stays near it
        if (it.seed == pushed && std::fabs(x - it.x) <= it.r + 30 && std::fabs(y - it.y) <= it.r + 30) b = &it;
    if (!b)
        for (Ball& it : balls)
            if (std::hypot(x - it.x, y - it.y) <= it.r + 10) b = &it;
    if (!b) {
        pushed = 0;
        if (!nearSnow(surfaces, x, y)) return;
        Ball fresh = {};
        fresh.x = x;
        fresh.y = y;
        fresh.r = 4;
        fresh.seed = (unsigned)rand() + 1;
        float level;
        if (groundUnder(surfaces, fresh, level)) fresh.y = level - fresh.r * FOOT;
        balls.push_back(fresh);
        b = &balls.back();
    }
    pushed = b->seed;
    float front = b->r * 0.6f, to = b->x;  // the ball goes in front of the mouse
    if (dx > 0 && to < x + front) to = x + front;
    if (dx < 0 && to > x - front) to = x - front;
    if (to == b->x) return;
    float moved = to - b->x;
    b->angle += moved / b->r;
    b->x = to;
    b->vx = b->vy = b->rest = 0;
    b->resting = false;
    collect(surfaces, *b);
    float level;
    if (groundUnder(surfaces, *b, level)) b->y = level - b->r * FOOT;  // if not, it falls from the edge
}

static void snowballs(const std::vector<Overlay*>& active, const std::vector<Surface*>& surfaces,
                      const std::vector<Win>& wins, POINT from, POINT mouse, float dt) {
    static float vx = 0, vy = 0, grabX = 0, grabY = 0;
    static bool leftWas = false;
    if (dt > 0) {
        float k = std::min(1.0f, dt * 18);
        vx += ((mouse.x - from.x) / dt - vx) * k;
        vy += ((mouse.y - from.y) / dt - vy) * k;
    }
    bool mid = cfg.balls && midDown, left = cfg.balls && leftGrab;
    // ball under the mouse, newest first
    auto under = [&]() {
        for (int i = (int)balls.size() - 1; i >= 0; i--)
            if (std::hypot(mouse.x - balls[i].x, mouse.y - balls[i].y) <= balls[i].r + 10) return i;
        return -1;
    };
    if (left && !leftWas) {
        int i = under();
        if (i >= 0) {
            inHand = balls[i];
            balls.erase(balls.begin() + i);
            inHand.resting = false;
            inHand.rest = 0;
            grabbing = true;
            grabX = inHand.x - mouse.x;
            grabY = inHand.y - mouse.y;
        }
    }
    leftWas = left;

    holding = mid && !grabbing;
    if (holding) {
        // walk the whole way of the mouse, so fast moves do not skip snow
        int steps = std::min(80, 1 + (int)(std::hypot((float)(mouse.x - from.x), (float)(mouse.y - from.y)) / 6));
        float dx = (mouse.x - from.x) / (float)steps;
        for (int i = 1; i <= steps; i++)
            push(surfaces, from.x + dx * i, from.y + (mouse.y - from.y) * (float)i / steps, dx);
    } else pushed = 0;

    if (grabbing && left) {
        inHand.angle += (mouse.x + grabX - inHand.x) / inHand.r * 0.3f;
        inHand.x = mouse.x + grabX;
        inHand.y = mouse.y + grabY;
    } else if (grabbing) {  // let it go
        inHand.vx = std::max(-3000.0f, std::min(3000.0f, vx));
        inHand.vy = std::max(-3000.0f, std::min(3000.0f, vy));
        balls.push_back(inHand);
        grabbing = false;
        inHand.r = 0;
    }

    for (size_t i = 0; i < balls.size();) {
        if (moveBall(balls[i], dt, active, surfaces, wins)) i++;
        else {
            crumble(active, balls[i]);
            balls.erase(balls.begin() + i);
        }
    }
    while (balls.size() > MAX_BALLS) {  // the oldest one goes
        crumble(active, balls[0]);
        balls.erase(balls.begin());
    }
    nearForPush = cfg.balls && nearSnow(surfaces, (float)mouse.x, (float)mouse.y);
    publishBalls(active);
}

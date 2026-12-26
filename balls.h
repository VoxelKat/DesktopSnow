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
            if (b.x >= o->area.left && b.x < o->area.right) ballSpots.push_back({ b.x, b.y, b.kind == 1 ? b.r + 24 : b.r });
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
static bool wantShot = false;  // the snowman will answer

// the ball of the snowman flies slowly, so it can be caught. It goes through everything
static bool moveEnemy(Ball& b, float dt) {
    b.rest += dt;
    b.vy += 220 * dt;
    b.x += b.vx * dt;
    b.y += b.vy * dt;
    b.angle += b.vx * dt / b.r;
    for (auto& o : overlays)
        if (b.x >= o->area.left && b.x < o->area.right && b.y < o->area.bottom) return b.rest < 6;
    return false;
}

// did a thrown ball fly past the snowman without a hit?
static void watchMiss(Ball& b, HMONITOR mon) {
    if (!b.thrown || !snowman.alive || !snowman.visible || snowman.mon != mon || flagTime > 0) return;
    float k = snowman.scale, d = std::hypot(b.x - snowman.x, b.y - (snowman.shownY - 45 * k));
    if (d < 230 * k) b.passed = true;
    if (b.passed && (d > 290 * k || b.resting)) {
        wantShot = true;
        b.thrown = b.passed = false;
    }
}

// returns false when the ball is broken
static bool moveBall(Ball& b, float dt, const std::vector<Overlay*>& active, const std::vector<Surface*>& surfaces,
                     const std::vector<Win>& wins) {
    if (b.kind == 1) return moveEnemy(b, dt);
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
        // a smaller ball can lie on a bigger one
        unsigned under = 0;
        for (Ball& other : balls) {
            if (&other == &b || !other.resting || b.r >= other.r * 0.92f || std::fabs(b.x - other.x) > other.r * 0.8f) continue;
            float level = other.y - other.r * 0.65f;
            if (oldY + foot <= other.y && b.y + foot >= level && level < best) {
                best = level;
                under = other.seed;
                heat = -1;
                other.rest = std::min(other.rest, b.rest);
            }
        }
        b.on = under;
        if (under) b.vx = 0;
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

    // a thrown ball breaks a handmade snowman, check the whole way so it does not jump over him
    float speed = std::hypot(b.vx, b.vy);
    if (speed > 300 && !made.empty()) {
        int steps = 1 + (int)(std::hypot(b.x - oldX, b.y - oldY) / 8);
        for (int i = 1; i <= steps; i++)
            if (hitMade(oldX + (b.x - oldX) * i / steps, oldY + (b.y - oldY) * i / steps, b.r, b.vx, o->flakes)) return false;
    }

    bool hitMan = snowman.alive && snowman.mon == o->mon && std::hypot(b.vx, b.vy) > 200 && touchesSnowman(b.x, b.y, b.r);
    if (hitMan && b.kind == 2) {  // his own ball came back: he gives up
        flagTime = aurora = 30;
        return false;
    }
    if (hitMan) {  // easter egg
        float sx = snowman.x;
        crumbleSnowman(o->flakes);
        launchRocket(sx, snowman.shownY - 50 * snowman.scale, o->area.top + (o->area.bottom - o->area.top) * rnd(0.12f, 0.25f), brightColor());
        return false;
    }
    watchMiss(b, o->mon);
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
            if (it.kind != 1 && std::hypot(x - it.x, y - it.y) <= it.r + 10) b = &it;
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

// three balls on each other (big, middle, small) become a snowman
static void buildSnowman(const std::vector<Win>& wins) {
    if (made.size() >= MAX_MADE) return;
    auto find = [](unsigned seed) {
        for (int i = 0; i < (int)balls.size(); i++)
            if (seed && balls[i].seed == seed && balls[i].resting) return i;
        return -1;
    };
    for (int t = 0; t < (int)balls.size(); t++) {
        if (!balls[t].resting || balls[t].r < 6) continue;
        int m = find(balls[t].on);
        if (m < 0 || balls[m].r < 9) continue;
        int base = find(balls[m].on);
        if (base < 0 || balls[base].r < 13 || balls[base].on) continue;
        Made man = {};
        man.x = balls[base].x;
        man.foot = balls[base].y + balls[base].r * FOOT + 2;
        man.r[0] = balls[base].r;
        man.r[1] = balls[m].r;
        man.r[2] = balls[t].r;
        man.seed = balls[base].seed;
        man.visible = true;
        for (const Win& w : wins)
            if (!w.full && !w.popup && man.x >= w.rc.left && man.x < w.rc.right && man.foot <= w.rc.top + 6 &&
                man.foot >= w.rc.top - 70) {
                man.on = w.hwnd;
                man.rc = w.rc;
                break;
            }
        made.push_back(man);
        unsigned gone[3] = { balls[t].seed, balls[m].seed, balls[base].seed };
        balls.erase(std::remove_if(balls.begin(), balls.end(), [&](const Ball& b) {
                        return b.seed == gone[0] || b.seed == gone[1] || b.seed == gone[2];
                    }), balls.end());
        return;
    }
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
            if (std::hypot(mouse.x - balls[i].x, mouse.y - balls[i].y) <= balls[i].r + (balls[i].kind == 1 ? 28 : 10))
                return i;
        return -1;
    };
    if (left && !leftWas) {
        int i = under();
        if (i >= 0) {
            inHand = balls[i];
            balls.erase(balls.begin() + i);
            inHand.resting = false;
            inHand.rest = 0;
            inHand.on = 0;
            if (inHand.kind == 1) inHand.kind = 2;  // caught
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
        inHand.thrown = std::hypot(inHand.vx, inHand.vy) > 250;
        inHand.passed = false;
        balls.push_back(inHand);
        grabbing = false;
        inHand.r = 0;
    }

    for (size_t i = 0; i < balls.size();) {
        if (moveBall(balls[i], dt, active, surfaces, wins)) i++;
        else {
            if (balls[i].thrown && balls[i].passed && snowman.alive && flagTime <= 0) wantShot = true;
            crumble(active, balls[i]);
            balls.erase(balls.begin() + i);
        }
    }
    while (balls.size() > MAX_BALLS) {  // the oldest one goes
        crumble(active, balls[0]);
        balls.erase(balls.begin());
    }
    buildSnowman(wins);

    static float wait = 0;  // the snowman throws back
    wait = std::max(0.0f, wait - dt);
    bool flying = grabbing && inHand.kind;
    for (const Ball& b : balls)
        if (b.kind == 1) flying = true;
    if (wantShot && snowman.alive && !flying && wait <= 0) {
        const float T = 1.8f;  // seconds to reach the mouse
        Ball b = {};
        b.x = snowman.x;
        b.y = snowman.shownY - 60 * snowman.scale;
        b.r = 13 * snowman.scale;
        b.vx = (mouse.x - b.x) / T;
        b.vy = (mouse.y - b.y) / T - 110 * T;
        b.seed = (unsigned)rand() + 1;
        b.kind = 1;
        balls.push_back(b);
        wait = 3;
    }
    wantShot = false;

    nearForPush = cfg.balls && nearSnow(surfaces, (float)mouse.x, (float)mouse.y);
    publishBalls(active);
}

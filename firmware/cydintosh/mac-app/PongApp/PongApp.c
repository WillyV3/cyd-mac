/*
 * Pong — smooth two-paddle pong for cydintosh.
 *
 * Controls:
 *   Joy Bonnet D-pad UP/DOWN (or BT keyboard arrow up/down) move the
 *   right paddle. Joystick stick UP/DOWN sends the same arrow scancodes
 *   via the chip-bridge, so the analog stick works too.
 *   SPACE / A button (Joy Bonnet) serves the ball.
 *   Cmd-N new game; Cmd-Q quit.
 *
 * AI on the left paddle. Difficulty self-tunes against the player's
 * recent score so the game stays interesting.
 *
 * Smoothness:
 *   - 30 fps tick (60-tick TickCount / 2)
 *   - Subpixel positions stored as Q8.8 fixed point (units of 1/256 px)
 *   - Per-tick incremental redraw: erase old paddle/ball rects, paint new.
 *     No full-screen repaints in the hot loop.
 */

#include <Devices.h>
#include <Events.h>
#include <Fonts.h>
#include <Menus.h>
#include <Memory.h>
#include <Quickdraw.h>
#include <Sound.h>
#include <TextEdit.h>
#include <ToolUtils.h>
#include <Windows.h>
#include <string.h>

#define appleMenuID 1
#define fileMenuID  2
#define mFileNew    1
#define mFileQuit   3

/* Court dims */
#define COURT_W   320
#define COURT_H   220  /* full landscape minus menubar (Mac menu = 20px) */
#define HEADER_H  14

/* Inset where paddles + ball live. */
#define FIELD_TOP    (HEADER_H + 2)
#define FIELD_BOTTOM (COURT_H - 2)
#define FIELD_LEFT   0
#define FIELD_RIGHT  COURT_W

/* Paddle + ball */
#define PADDLE_W  4
#define PADDLE_H  28
#define BALL_SZ   5
#define PADDLE_LEFT_X   8
#define PADDLE_RIGHT_X  (COURT_W - 8 - PADDLE_W)

/* Speeds (in pixels per second). Convert to Q8.8 units per tick at 30 fps. */
#define FPS              30
#define PADDLE_PX_PER_S  170
#define BALL_PX_PER_S    140
#define BALL_MAX_PX_PER_S 240
#define AI_PX_PER_S      150  /* slightly slower than player */
#define POINTS_TO_WIN    7

/* Q8.8 helpers */
#define Q(v)    ((long)((v) << 8))
#define UNQ(q)  ((short)((q) >> 8))

#define PADDLE_VEL Q(PADDLE_PX_PER_S / FPS)
#define AI_VEL     Q(AI_PX_PER_S / FPS)

#define TICK_TICKS 2 /* 60 ticks/sec → 33ms */

static WindowPtr  gWindow;
static MenuHandle gAppleMenu, gFileMenu;
static Boolean    gQuit;
static long       next_tick;

static enum { S_TITLE, S_SERVE, S_PLAY, S_OVER } gstate = S_TITLE;

static long left_y, right_y;          /* paddle top Y in Q8.8 */
static long ball_x, ball_y;           /* ball top-left in Q8.8 */
static long ball_vx, ball_vy;         /* ball velocity in Q8.8 per tick */
static short prev_left_y, prev_right_y;
static short prev_ball_x, prev_ball_y;
static int player_score, ai_score;
static int who_serves; /* 0 = left, 1 = right */
/* Mac System 3.2 doesn't deliver keyUp to apps, so we can't track "held"
 * state. Instead, each key-down (and autoKey-repeat) shoves the paddle
 * by PADDLE_KEY_STEP pixels. autoKey fires at ~30/s = smooth motion. */
#define PADDLE_KEY_STEP 6
static int ai_skill_bps;   /* AI base pixels/sec, adjusts with score */

/* tiny RNG */
static unsigned long lcg = 0xdeadbeefUL;
static int rand_range(int hi) {
    lcg = lcg * 1103515245u + 12345u;
    return (int)((lcg >> 16) % (unsigned)hi);
}

static void c2p(const char *s, StringPtr p) {
    int n = 0;
    while (s[n] && n < 255) { p[n + 1] = (unsigned char)s[n]; n++; }
    p[0] = (unsigned char)n;
}

static void itoa10(long v, char *out) {
    char rev[12]; int n = 0;
    if (v == 0) { out[0] = '0'; out[1] = 0; return; }
    while (v > 0) { rev[n++] = '0' + (v % 10); v /= 10; }
    for (int i = 0; i < n; i++) out[i] = rev[n - 1 - i];
    out[n] = 0;
}

static void draw_scorebar(void) {
    Rect r = {0, 0, HEADER_H, COURT_W};
    EraseRect(&r);
    /* Center divider line under header */
    MoveTo(0, HEADER_H);
    LineTo(COURT_W, HEADER_H);

    TextFont(0); TextSize(12); TextFace(bold);
    char sl[8], sr[8];
    itoa10(ai_score, sl);
    itoa10(player_score, sr);
    Str255 a, b;
    int ln = strlen(sl);
    int rn = strlen(sr);
    memcpy(a + 1, sl, ln); a[0] = ln;
    memcpy(b + 1, sr, rn); b[0] = rn;
    /* AI score left-of-center, player right-of-center */
    int cx = COURT_W / 2;
    int wa = StringWidth(a);
    MoveTo(cx - 24 - wa, 12);
    DrawString(a);
    MoveTo(cx + 24, 12);
    DrawString(b);

    TextFace(0); TextSize(9);
    MoveTo(cx - 12, 12);
    DrawString("\pPONG");
}

static void draw_dashed_midline(void) {
    /* 6-on / 4-off vertical dashes */
    int x = COURT_W / 2 - 1;
    Rect r;
    r.left = x; r.right = x + 2;
    for (int y = FIELD_TOP + 2; y < FIELD_BOTTOM; y += 10) {
        r.top = y;
        r.bottom = y + 6;
        if (r.bottom > FIELD_BOTTOM) r.bottom = FIELD_BOTTOM;
        PaintRect(&r);
    }
}

static void paddle_rect(int paddle_x, short paddle_y, Rect *r) {
    r->left = paddle_x;
    r->top = paddle_y;
    r->right = paddle_x + PADDLE_W;
    r->bottom = paddle_y + PADDLE_H;
}

static void ball_rect(short bx, short by, Rect *r) {
    r->left = bx; r->top = by;
    r->right = bx + BALL_SZ;
    r->bottom = by + BALL_SZ;
}

static void erase_rect_at(short x, short y, short w, short h) {
    Rect r; r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    EraseRect(&r);
}

static void redraw_full(void) {
    SetPort(gWindow);
    Rect all = {0, 0, COURT_H, COURT_W};
    EraseRect(&all);
    draw_scorebar();
    draw_dashed_midline();
    Rect r;
    paddle_rect(PADDLE_LEFT_X,  UNQ(left_y),  &r); PaintRect(&r);
    paddle_rect(PADDLE_RIGHT_X, UNQ(right_y), &r); PaintRect(&r);
    ball_rect(UNQ(ball_x), UNQ(ball_y), &r); PaintRect(&r);
    prev_left_y  = UNQ(left_y);
    prev_right_y = UNQ(right_y);
    prev_ball_x  = UNQ(ball_x);
    prev_ball_y  = UNQ(ball_y);
}

static void draw_overlay(const char *line1, const char *line2) {
    TextFont(0); TextSize(12); TextFace(bold);
    Str255 a, b; c2p(line1, a); c2p(line2, b);
    int w1 = StringWidth(a), w2 = StringWidth(b);
    int cx = COURT_W / 2, cy = COURT_H / 2;
    MoveTo(cx - w1 / 2, cy - 4); DrawString(a);
    TextFace(0); TextSize(10);
    MoveTo(cx - w2 / 2, cy + 16); DrawString(b);
}

static void serve(int dir) {
    /* Ball starts at center, angled toward `dir` side (-1 left, +1 right). */
    ball_x = Q((COURT_W - BALL_SZ) / 2);
    ball_y = Q((FIELD_TOP + FIELD_BOTTOM - BALL_SZ) / 2);
    long base = Q(BALL_PX_PER_S / FPS);
    ball_vx = dir * base;
    /* random vertical component, but smaller than horizontal so it crosses */
    long vy = (long)(rand_range(base * 2) - base);
    if (vy > -Q(1) && vy < Q(1)) vy = Q(1) * (rand_range(2) ? 1 : -1);
    ball_vy = vy;
    gstate = S_PLAY;
}

static void new_game(void) {
    left_y  = Q((FIELD_TOP + FIELD_BOTTOM - PADDLE_H) / 2);
    right_y = left_y;
    player_score = ai_score = 0;
    who_serves = rand_range(2);
    ai_skill_bps = AI_PX_PER_S;
    gstate = S_SERVE;
    redraw_full();
}

static void point_to(int who) {
    /* who 0 = left (AI), 1 = right (player) */
    if (who == 0) ai_score++;
    else          player_score++;
    /* Auto-tune AI: harder when player ahead, easier when behind. Stay
     * comfortably beatable. */
    int diff = player_score - ai_score;
    ai_skill_bps = AI_PX_PER_S + diff * 12;
    if (ai_skill_bps < 90)  ai_skill_bps = 90;
    if (ai_skill_bps > 200) ai_skill_bps = 200;
    SysBeep(1);
    if (ai_score >= POINTS_TO_WIN || player_score >= POINTS_TO_WIN) {
        gstate = S_OVER;
    } else {
        who_serves = who; /* loser serves */
        gstate = S_SERVE;
    }
    redraw_full();
}

static void clamp_paddle(long *y) {
    long max_y = Q(FIELD_BOTTOM - PADDLE_H);
    if (*y < Q(FIELD_TOP))  *y = Q(FIELD_TOP);
    if (*y > max_y)         *y = max_y;
}

static void update_paddles(void) {
    /* Player paddle is moved by handle_key directly; just clamp here. */
    clamp_paddle(&right_y);

    /* AI: track ball center. Move toward it at AI_VEL, but with a small
     * dead-zone so it doesn't jitter. Add randomness when ball is far so
     * it's beatable. */
    long ball_center_y = ball_y + Q(BALL_SZ / 2);
    long paddle_center_y = left_y + Q(PADDLE_H / 2);
    long delta = ball_center_y - paddle_center_y;
    /* Soften reaction when ball is on player's side (give human a chance) */
    if (ball_vx > 0) {
        /* Ball going away — drift toward center to look natural */
        long center = Q((FIELD_TOP + FIELD_BOTTOM - PADDLE_H) / 2) + Q(PADDLE_H / 2);
        delta = center - paddle_center_y;
        delta /= 2;
    }
    long ai_vel = Q(ai_skill_bps / FPS);
    long step = delta;
    if (step > ai_vel)  step = ai_vel;
    if (step < -ai_vel) step = -ai_vel;
    /* small intentional miss: occasionally wobble */
    if (rand_range(60) == 0) step = -step / 2;
    left_y += step;
    clamp_paddle(&left_y);
}

static void bounce_off_paddle(int paddle_x, short paddle_y, int dir) {
    /* dir = +1 right paddle deflecting ball leftward, -1 left paddle deflecting right */
    /* Adjust vy based on where on the paddle the ball hit. */
    short by = UNQ(ball_y) + BALL_SZ / 2;
    short py_center = paddle_y + PADDLE_H / 2;
    short offset = by - py_center; /* range roughly -PADDLE_H/2 .. PADDLE_H/2 */
    /* Map offset to angle: scale to vy units. */
    long new_vy = (long)offset * Q(1) * 6 / (PADDLE_H / 2);
    long base = Q(BALL_PX_PER_S / FPS);
    /* slightly speed up after each hit, capped */
    long mag_x = ball_vx < 0 ? -ball_vx : ball_vx;
    mag_x += Q(2);
    long cap = Q(BALL_MAX_PX_PER_S / FPS);
    if (mag_x > cap) mag_x = cap;
    ball_vx = (dir < 0) ? mag_x : -mag_x;
    ball_vy = new_vy;
    SysBeep(0); /* soft click */
    (void)paddle_x;
}

static Boolean intersects(Rect a, Rect b) {
    return !(a.right <= b.left || b.right <= a.left ||
             a.bottom <= b.top || b.bottom <= a.top);
}

static void tick(void) {
    if (gstate != S_PLAY) return;

    update_paddles();

    /* Move ball */
    ball_x += ball_vx;
    ball_y += ball_vy;

    /* Bounce off top/bottom walls */
    if (ball_y < Q(FIELD_TOP)) {
        ball_y = Q(FIELD_TOP);
        ball_vy = -ball_vy;
    }
    long max_by = Q(FIELD_BOTTOM - BALL_SZ);
    if (ball_y > max_by) {
        ball_y = max_by;
        ball_vy = -ball_vy;
    }

    /* Paddle collisions */
    Rect b, p;
    ball_rect(UNQ(ball_x), UNQ(ball_y), &b);
    paddle_rect(PADDLE_LEFT_X, UNQ(left_y), &p);
    if (ball_vx < 0 && intersects(b, p)) {
        bounce_off_paddle(PADDLE_LEFT_X, UNQ(left_y), -1);
        ball_x = Q(PADDLE_LEFT_X + PADDLE_W);
    }
    paddle_rect(PADDLE_RIGHT_X, UNQ(right_y), &p);
    if (ball_vx > 0 && intersects(b, p)) {
        bounce_off_paddle(PADDLE_RIGHT_X, UNQ(right_y), +1);
        ball_x = Q(PADDLE_RIGHT_X - BALL_SZ);
    }

    /* Out of bounds */
    if (ball_x < Q(0)) { point_to(1); return; }
    if (ball_x > Q(COURT_W)) { point_to(0); return; }

    /* Incremental redraw: erase prev paddle/ball if moved, then paint */
    SetPort(gWindow);
    short ny;
    short nbx = UNQ(ball_x), nby = UNQ(ball_y);

    ny = UNQ(left_y);
    if (ny != prev_left_y) {
        erase_rect_at(PADDLE_LEFT_X, prev_left_y, PADDLE_W, PADDLE_H);
        Rect r; paddle_rect(PADDLE_LEFT_X, ny, &r); PaintRect(&r);
        prev_left_y = ny;
    }
    ny = UNQ(right_y);
    if (ny != prev_right_y) {
        erase_rect_at(PADDLE_RIGHT_X, prev_right_y, PADDLE_W, PADDLE_H);
        Rect r; paddle_rect(PADDLE_RIGHT_X, ny, &r); PaintRect(&r);
        prev_right_y = ny;
    }
    if (nbx != prev_ball_x || nby != prev_ball_y) {
        erase_rect_at(prev_ball_x, prev_ball_y, BALL_SZ, BALL_SZ);
        Rect r; ball_rect(nbx, nby, &r); PaintRect(&r);
        /* Repaint midline + paddles if ball erased over them */
        prev_ball_x = nbx; prev_ball_y = nby;
        /* Cheap restore: redraw any dashed midline cell the erase crossed */
        if (prev_ball_x + BALL_SZ >= COURT_W / 2 - 1 &&
            prev_ball_x <= COURT_W / 2 + 1) {
            draw_dashed_midline();
            Rect rr;
            paddle_rect(PADDLE_LEFT_X,  prev_left_y,  &rr); PaintRect(&rr);
            paddle_rect(PADDLE_RIGHT_X, prev_right_y, &rr); PaintRect(&rr);
            Rect br; ball_rect(prev_ball_x, prev_ball_y, &br); PaintRect(&br);
        }
    }
}

static void move_player(int dir) {
    /* dir: -1 up, +1 down. Step in Q8.8 units. */
    right_y += dir * Q(PADDLE_KEY_STEP);
    clamp_paddle(&right_y);
    /* Repaint immediately so player movement feels responsive even
     * between ticks. */
    SetPort(gWindow);
    short ny = UNQ(right_y);
    if (ny != prev_right_y) {
        erase_rect_at(PADDLE_RIGHT_X, prev_right_y, PADDLE_W, PADDLE_H);
        Rect r; paddle_rect(PADDLE_RIGHT_X, ny, &r); PaintRect(&r);
        prev_right_y = ny;
    }
}

static void handle_key(char c) {
    /* Move actions — fire on every keyDown or autoKey. */
    if (c == 0x1e || c == 'w' || c == 'W') { move_player(-1); return; }
    if (c == 0x1f || c == 's' || c == 'S') { move_player(+1); return; }

    if (gstate == S_TITLE && (c == ' ' || c == 0x0d || c == 0x03)) {
        new_game();
    } else if (gstate == S_SERVE && (c == ' ' || c == 0x0d || c == 0x03)) {
        serve(who_serves ? 1 : -1);
    } else if (gstate == S_OVER && (c == ' ' || c == 0x0d || c == 0x03)) {
        new_game();
    }
}

static void init_toolbox(void) {
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0L);
    InitCursor();
    FlushEvents(everyEvent, 0);
}

static void build_menus(void) {
    Str255 t;
    unsigned char ap[2]; ap[0] = 1; ap[1] = 0x14;
    gAppleMenu = NewMenu(appleMenuID, ap);
    c2p("About Pong...", t); AppendMenu(gAppleMenu, t);
    c2p("-", t);             AppendMenu(gAppleMenu, t);
    AppendResMenu(gAppleMenu, 'DRVR');
    InsertMenu(gAppleMenu, 0);
    c2p("File", t); gFileMenu = NewMenu(fileMenuID, t);
    c2p("New Game/N", t); AppendMenu(gFileMenu, t);
    c2p("-", t);          AppendMenu(gFileMenu, t);
    c2p("Quit/Q", t);     AppendMenu(gFileMenu, t);
    InsertMenu(gFileMenu, 0);
    DrawMenuBar();
}

static void do_menu(long sel) {
    short menu = HiWord(sel);
    short item = LoWord(sel);
    if (menu == appleMenuID) {
        if (item > 2) {
            Str255 n; GetMenuItemText(gAppleMenu, item, n);
            OpenDeskAcc(n);
            SetPort(gWindow);
        }
    } else if (menu == fileMenuID) {
        if (item == mFileNew) new_game();
        else if (item == mFileQuit) gQuit = true;
    }
    HiliteMenu(0);
}

int main(void) {
    init_toolbox();
    build_menus();
    Str255 wname; c2p("Pong", wname);
    Rect wb = {21, 0, 21 + COURT_H, COURT_W};
    gWindow = NewWindow(NULL, &wb, wname, true,
                        documentProc, (WindowPtr)-1L, true, 0);
    SetPort(gWindow);
    lcg ^= (unsigned long)TickCount();

    /* Initial idle state — show title until SPACE */
    left_y  = Q((FIELD_TOP + FIELD_BOTTOM - PADDLE_H) / 2);
    right_y = left_y;
    ball_x  = Q((COURT_W - BALL_SZ) / 2);
    ball_y  = Q((FIELD_TOP + FIELD_BOTTOM - BALL_SZ) / 2);
    redraw_full();
    draw_overlay("PONG", "Press SPACE to play");

    next_tick = TickCount() + TICK_TICKS;

    EventRecord ev;
    while (!gQuit) {
        SystemTask();
        long now = TickCount();
        if (gstate == S_PLAY && now >= next_tick) {
            tick();
            next_tick = now + TICK_TICKS;
        }
        /* Joy Bonnet paddle control: mirror the cursor's Y into the right
         * paddle. The stick generates mouse-delta packets, so cursor Y
         * tracks the stick in real time. Centered paddle = cursor at
         * paddle midline. */
        if (gstate == S_PLAY) {
            Point mp; GetMouse(&mp);
            short min_y = FIELD_TOP;
            short max_y = FIELD_BOTTOM - PADDLE_H;
            short target = mp.v - (PADDLE_H / 2);
            if (target < min_y) target = min_y;
            if (target > max_y) target = max_y;
            right_y = Q(target);
        }
        if (GetNextEvent(everyEvent, &ev)) {
            switch (ev.what) {
            case mouseDown: {
                WindowPtr win;
                short part = FindWindow(ev.where, &win);
                if (part == inMenuBar)      do_menu(MenuSelect(ev.where));
                else if (part == inDrag)    DragWindow(win, ev.where, &qd.screenBits.bounds);
                else if (part == inGoAway && TrackGoAway(win, ev.where)) gQuit = true;
                else if (part == inContent) {
                    /* Joy Bonnet A-button click = serve / start / new game */
                    if (gstate == S_TITLE || gstate == S_OVER) new_game();
                    else if (gstate == S_SERVE) serve(who_serves ? 1 : -1);
                }
                break;
            }
            case keyDown:
            case autoKey: {
                char c = ev.message & charCodeMask;
                if (ev.modifiers & cmdKey) {
                    long sel = MenuKey(c);
                    if (HiWord(sel)) do_menu(sel);
                } else {
                    handle_key(c);
                }
                break;
            }
            case updateEvt: {
                WindowPtr win = (WindowPtr)ev.message;
                BeginUpdate(win);
                SetPort(win);
                redraw_full();
                if (gstate == S_TITLE) draw_overlay("PONG", "Press SPACE to play");
                else if (gstate == S_SERVE) draw_overlay("Get ready", "SPACE to serve");
                else if (gstate == S_OVER) {
                    if (player_score > ai_score) draw_overlay("YOU WIN", "SPACE for new game");
                    else                         draw_overlay("AI WINS", "SPACE for new game");
                }
                EndUpdate(win);
                break;
            }
            }
        }
    }
    return 0;
}

/* Breakout — joystick paddle, bouncing ball, brick clearing.
 *
 * Joystick X drives the paddle via the cursor's X position. A button
 * (mouse click in window) launches the ball from the paddle when ready,
 * also starts a new game when the title / game-over / win overlay is up.
 * Cmd-Q quits. Clear all bricks to win. Ball off the bottom loses a life
 * (3 lives).
 */

#include <Devices.h>
#include <Events.h>
#include <Fonts.h>
#include <Memory.h>
#include <Menus.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Sound.h>
#include <Types.h>
#include <Windows.h>

#include <stdio.h>
#include <string.h>

#define appleMenuID 1
#define fileMenuID  2

#define mFileNew  1
#define mFileQuit 3

#define COURT_W  320
#define COURT_H  220
#define HEADER_H 14

#define PADDLE_Y (COURT_H - 14)
#define PADDLE_W 48
#define PADDLE_H 5
#define BALL_SZ  5

#define BRICK_ROWS 4
#define BRICK_COLS 8
#define BRICK_W    (COURT_W / BRICK_COLS)
#define BRICK_H    12
#define BRICK_TOP  (HEADER_H + 8)

#define FPS        30
#define TICK_TICKS (60 / FPS)
#define BALL_SPEED 5

#define Q(x)   ((long)(x) << 8)
#define UNQ(x) ((short)((x) >> 8))

typedef enum { S_READY, S_PLAY, S_OVER, S_WIN } GState;

static WindowPtr  gWindow;
static MenuHandle gAppleMenu, gFileMenu;
static Boolean    gQuit = false;
static GState     gstate = S_READY;

static short paddle_x;
static long  ball_x, ball_y;
static long  ball_vx, ball_vy;
static int   bricks[BRICK_ROWS][BRICK_COLS];
static int   bricks_left;
static int   lives = 3;
static int   score = 0;
static long  next_tick;

static void c2p(const char *src, StringPtr dst) {
    int n = 0;
    while (src[n] && n < 255) { dst[n + 1] = (unsigned char)src[n]; n++; }
    dst[0] = (unsigned char)n;
}

static void paddle_rect(Rect *r) {
    r->left = paddle_x; r->top = PADDLE_Y;
    r->right = paddle_x + PADDLE_W; r->bottom = PADDLE_Y + PADDLE_H;
}

static void ball_rect(Rect *r) {
    short bx = UNQ(ball_x); short by = UNQ(ball_y);
    r->left = bx; r->top = by;
    r->right = bx + BALL_SZ; r->bottom = by + BALL_SZ;
}

static void brick_rect(int row, int col, Rect *r) {
    r->left = col * BRICK_W;
    r->top = BRICK_TOP + row * BRICK_H;
    r->right = r->left + BRICK_W - 1;
    r->bottom = r->top + BRICK_H - 1;
}

static void reset_bricks(void) {
    bricks_left = 0;
    for (int r = 0; r < BRICK_ROWS; r++)
        for (int c = 0; c < BRICK_COLS; c++) {
            bricks[r][c] = 1; bricks_left++;
        }
}

static void center_paddle(void) {
    paddle_x = (COURT_W - PADDLE_W) / 2;
}

static void place_ball_on_paddle(void) {
    ball_x = Q(paddle_x + PADDLE_W / 2 - BALL_SZ / 2);
    ball_y = Q(PADDLE_Y - BALL_SZ - 1);
    ball_vx = 0; ball_vy = 0;
}

static void launch_ball(void) {
    ball_vx = (TickCount() & 1) ? Q(2) : -Q(2);
    ball_vy = -Q(BALL_SPEED);
    gstate = S_PLAY;
    next_tick = TickCount() + TICK_TICKS;
}

static void draw_status(void) {
    SetPort(gWindow);
    Rect hr; SetRect(&hr, 0, 0, COURT_W, HEADER_H);
    EraseRect(&hr);
    MoveTo(0, HEADER_H - 1); LineTo(COURT_W, HEADER_H - 1);
    char buf[40];
    sprintf(buf, "Score %d   Lives %d   Bricks %d", score, lives, bricks_left);
    Str255 p; c2p(buf, p);
    MoveTo(4, HEADER_H - 4);
    DrawString(p);
}

static void draw_one_brick(int row, int col) {
    if (!bricks[row][col]) return;
    Rect r; brick_rect(row, col, &r);
    PaintRect(&r);
}

static void draw_all_bricks(void) {
    SetPort(gWindow);
    for (int r = 0; r < BRICK_ROWS; r++)
        for (int c = 0; c < BRICK_COLS; c++) draw_one_brick(r, c);
}

static void redraw_full(void) {
    SetPort(gWindow);
    EraseRect(&(*gWindow).portRect);
    draw_status();
    draw_all_bricks();
    Rect r; paddle_rect(&r); PaintRect(&r);
    ball_rect(&r); PaintRect(&r);
}

static void overlay(const char *line1, const char *line2) {
    SetPort(gWindow);
    Str255 p1, p2;
    c2p(line1, p1); c2p(line2, p2);
    TextSize(14); TextFace(bold);
    short w = StringWidth(p1);
    MoveTo((COURT_W - w) / 2, COURT_H / 2 - 4);
    DrawString(p1);
    TextSize(10); TextFace(0);
    w = StringWidth(p2);
    MoveTo((COURT_W - w) / 2, COURT_H / 2 + 14);
    DrawString(p2);
    TextSize(12);
}

static void new_game(void) {
    score = 0; lives = 3;
    reset_bricks();
    center_paddle();
    place_ball_on_paddle();
    gstate = S_READY;
    redraw_full();
    overlay("READY", "Click to launch ball");
}

static void erase_rect(Rect *r) { SetPort(gWindow); EraseRect(r); }
static void paint_rect(Rect *r) { SetPort(gWindow); PaintRect(r); }

static void tick(void) {
    Rect br_old; ball_rect(&br_old); erase_rect(&br_old);
    Rect pr_old; paddle_rect(&pr_old); erase_rect(&pr_old);

    /* Move paddle to follow cursor X (clamped). */
    Point mp; GetMouse(&mp);
    short target = mp.h - PADDLE_W / 2;
    if (target < 0) target = 0;
    if (target > COURT_W - PADDLE_W) target = COURT_W - PADDLE_W;
    paddle_x = target;

    /* Step ball */
    ball_x += ball_vx;
    ball_y += ball_vy;

    /* Wall collisions */
    if (UNQ(ball_x) < 0) { ball_x = 0; ball_vx = -ball_vx; }
    if (UNQ(ball_x) + BALL_SZ > COURT_W) {
        ball_x = Q(COURT_W - BALL_SZ); ball_vx = -ball_vx;
    }
    if (UNQ(ball_y) < HEADER_H) { ball_y = Q(HEADER_H); ball_vy = -ball_vy; }

    /* Off bottom = life lost */
    if (UNQ(ball_y) > COURT_H) {
        lives--;
        if (lives <= 0) {
            gstate = S_OVER;
            redraw_full();
            overlay("GAME OVER", "Cmd-N for new game");
            return;
        }
        center_paddle();
        place_ball_on_paddle();
        gstate = S_READY;
        redraw_full();
        overlay("READY", "Click to launch ball");
        return;
    }

    /* Paddle collision (ball moving down) */
    Rect br; ball_rect(&br);
    Rect pr; paddle_rect(&pr);
    if (ball_vy > 0 &&
        br.bottom >= pr.top && br.top <= pr.bottom &&
        br.right >= pr.left && br.left <= pr.right) {
        ball_y = Q(pr.top - BALL_SZ - 1);
        ball_vy = -ball_vy;
        /* English based on hit position relative to paddle center. */
        short hit_off = (br.left + BALL_SZ / 2) - (pr.left + PADDLE_W / 2);
        ball_vx = Q(hit_off) / 6;
        if (ball_vx > Q(6)) ball_vx = Q(6);
        if (ball_vx < -Q(6)) ball_vx = -Q(6);
    }

    /* Brick collision — sample the cell under the ball center. */
    short cx = UNQ(ball_x) + BALL_SZ / 2;
    short cy = UNQ(ball_y) + BALL_SZ / 2;
    int row = (cy - BRICK_TOP) / BRICK_H;
    int col = cx / BRICK_W;
    if (row >= 0 && row < BRICK_ROWS && col >= 0 && col < BRICK_COLS &&
        bricks[row][col]) {
        bricks[row][col] = 0;
        bricks_left--;
        score += 10;
        ball_vy = -ball_vy;
        Rect cr; brick_rect(row, col, &cr); erase_rect(&cr);
        draw_status();
        if (bricks_left == 0) {
            gstate = S_WIN;
            redraw_full();
            overlay("YOU WIN", "Cmd-N for new game");
            return;
        }
    }

    /* Redraw paddle + ball at new positions. */
    Rect pr_new; paddle_rect(&pr_new); paint_rect(&pr_new);
    Rect br_new; ball_rect(&br_new);   paint_rect(&br_new);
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
    c2p("About Breakout...", t); AppendMenu(gAppleMenu, t);
    c2p("-", t);                  AppendMenu(gAppleMenu, t);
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
        if (item == mFileNew)       new_game();
        else if (item == mFileQuit) gQuit = true;
    }
    HiliteMenu(0);
}

int main(void) {
    init_toolbox();
    build_menus();

    Str255 wname; c2p("Breakout", wname);
    Rect wb = {21, 0, 21 + COURT_H, COURT_W};
    gWindow = NewWindow(NULL, &wb, wname, true,
                        documentProc, (WindowPtr)-1L, true, 0);
    SetPort(gWindow);

    new_game();
    next_tick = TickCount() + TICK_TICKS;

    EventRecord ev;
    while (!gQuit) {
        SystemTask();
        long now = TickCount();
        if (gstate == S_PLAY && now >= next_tick) {
            tick();
            next_tick = now + TICK_TICKS;
        }
        if (GetNextEvent(everyEvent, &ev)) {
            switch (ev.what) {
            case mouseDown: {
                WindowPtr win;
                short part = FindWindow(ev.where, &win);
                if (part == inMenuBar)      do_menu(MenuSelect(ev.where));
                else if (part == inDrag)    DragWindow(win, ev.where, &qd.screenBits.bounds);
                else if (part == inGoAway && TrackGoAway(win, ev.where)) gQuit = true;
                else if (part == inContent && win == gWindow) {
                    /* Click in the play area = launch (or new game from overlay). */
                    if (gstate == S_READY)      launch_ball();
                    else if (gstate == S_OVER)  new_game();
                    else if (gstate == S_WIN)   new_game();
                }
                break;
            }
            case keyDown:
            case autoKey: {
                char c = ev.message & charCodeMask;
                if (ev.modifiers & cmdKey) {
                    long sel = MenuKey(c);
                    if (HiWord(sel)) do_menu(sel);
                } else if (c == ' ' || c == 0x0d) {
                    if (gstate == S_READY)      launch_ball();
                    else if (gstate == S_OVER)  new_game();
                    else if (gstate == S_WIN)   new_game();
                }
                break;
            }
            case updateEvt: {
                WindowPtr win = (WindowPtr)ev.message;
                BeginUpdate(win);
                if (win == gWindow) { SetPort(win); redraw_full(); }
                EndUpdate(win);
                break;
            }
            }
        }
    }
    return 0;
}

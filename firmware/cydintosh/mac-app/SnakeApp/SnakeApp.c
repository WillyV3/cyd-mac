/*
 * Snake — classic snake on cydintosh.
 *
 * Controls: arrow keys (Joy Bonnet D-pad or BT keyboard).
 *           Space to start / restart after game over.
 *           Cmd-Q to quit.
 */

#include <Devices.h>
#include <Events.h>
#include <Fonts.h>
#include <Menus.h>
#include <Memory.h>
#include <Quickdraw.h>
#include <TextEdit.h>
#include <ToolUtils.h>
#include <Windows.h>
#include <string.h>

#define appleMenuID 1
#define fileMenuID  2
#define mAppleAbout 1
#define mFileNew    1
#define mFileQuit   3

/* Grid: cells of CELL pixels, GRID_W x GRID_H. Window inside is
 * CELL*GRID_W wide, CELL*GRID_H + HEADER_H tall. */
#define CELL      8
#define GRID_W    38
#define GRID_H    24
#define HEADER_H  16
#define MAX_SNAKE (GRID_W * GRID_H)

#define TICK_TICKS 4  /* 60 ticks/sec → ~67ms per step (~15 fps) */

static WindowPtr  gWindow;
static MenuHandle gAppleMenu, gFileMenu;
static Boolean    gQuit;

/* Game state */
static short sx[MAX_SNAKE]; /* snake cells, head at index 0 */
static short sy[MAX_SNAKE];
static int   slen;
static int   dx, dy;        /* current direction in cells */
static int   pending_dx, pending_dy;
static int   food_x, food_y;
static long  score;
static enum { STATE_TITLE, STATE_PLAY, STATE_OVER } gstate;
static long  next_tick;

static void draw_food(void);
static void draw_status_bar(void);

/* Window rect — landscape minus menubar. */
static Rect kWindowBounds = {21, 0, 21 + HEADER_H + GRID_H * CELL, GRID_W * CELL};

static void c2p(const char *s, StringPtr p) {
    int n = 0;
    while (s[n] && n < 255) { p[n + 1] = (unsigned char)s[n]; n++; }
    p[0] = (unsigned char)n;
}

static void itoa10(long v, char *out) {
    /* simple, non-negative */
    char rev[12];
    int n = 0;
    if (v == 0) { out[0] = '0'; out[1] = 0; return; }
    while (v > 0) { rev[n++] = '0' + (v % 10); v /= 10; }
    for (int i = 0; i < n; i++) out[i] = rev[n - 1 - i];
    out[n] = 0;
}

static unsigned long lcg = 0x12345678;
static int rand_range(int hi) {
    lcg = lcg * 1103515245u + 12345u;
    return (int)((lcg >> 16) % (unsigned)hi);
}

static Boolean cell_in_snake(int x, int y) {
    for (int i = 0; i < slen; i++) if (sx[i] == x && sy[i] == y) return true;
    return false;
}

static void place_food(void) {
    for (int tries = 0; tries < 200; tries++) {
        int x = rand_range(GRID_W);
        int y = rand_range(GRID_H);
        if (!cell_in_snake(x, y)) { food_x = x; food_y = y; return; }
    }
    food_x = 0; food_y = 0;
}

static void reset_game(void) {
    slen = 4;
    for (int i = 0; i < slen; i++) {
        sx[i] = GRID_W / 2 - i;
        sy[i] = GRID_H / 2;
    }
    dx = 1; dy = 0;
    pending_dx = 1; pending_dy = 0;
    score = 0;
    lcg ^= (unsigned long)TickCount();
    place_food();
}

static void draw_status_bar(void) {
    Rect r;
    r.top = 0; r.left = 0; r.bottom = HEADER_H; r.right = GRID_W * CELL;
    PaintRect(&r);
    TextMode(srcXor);
    TextFont(0); TextSize(10); TextFace(bold);
    char buf[24];
    char score_buf[12];
    itoa10(score, score_buf);
    int p = 0;
    const char *prefix = "SNAKE   score ";
    while (prefix[p]) { buf[p] = prefix[p]; p++; }
    int si = 0;
    while (score_buf[si]) { buf[p++] = score_buf[si++]; }
    Str255 ps;
    memcpy(ps + 1, buf, p);
    ps[0] = (unsigned char)p;
    MoveTo(8, 12);
    DrawString(ps);
    TextFace(0);
    TextMode(srcOr);
}

static void draw_cell(int x, int y, Boolean filled) {
    Rect r;
    r.top = HEADER_H + y * CELL;
    r.left = x * CELL;
    r.bottom = r.top + CELL;
    r.right = r.left + CELL;
    /* inset 1 px for grid line */
    InsetRect(&r, 1, 1);
    if (filled) PaintRect(&r);
    else        FrameRect(&r);
}

static void draw_play(void) {
    /* Clear play area only */
    Rect play;
    play.top = HEADER_H; play.left = 0;
    play.bottom = HEADER_H + GRID_H * CELL; play.right = GRID_W * CELL;
    EraseRect(&play);

    /* Border around play area */
    FrameRect(&play);

    /* Food */
    draw_food();

    /* Snake */
    for (int i = 0; i < slen; i++) draw_cell(sx[i], sy[i], true);
}

static void draw_overlay(const char *line1, const char *line2) {
    /* dim the play area then write a centered message */
    TextFont(0); TextSize(12); TextFace(bold);
    Str255 a, b;
    c2p(line1, a);
    c2p(line2, b);
    int w1 = StringWidth(a);
    int w2 = StringWidth(b);
    int cx = (GRID_W * CELL) / 2;
    int cy = HEADER_H + (GRID_H * CELL) / 2;
    MoveTo(cx - w1 / 2, cy - 4);
    DrawString(a);
    TextFace(0);
    TextSize(10);
    MoveTo(cx - w2 / 2, cy + 14);
    DrawString(b);
}

static void redraw(void) {
    SetPort(gWindow);
    draw_status_bar();
    draw_play();
    if (gstate == STATE_TITLE) {
        draw_overlay("SNAKE", "Press SPACE to play");
    } else if (gstate == STATE_OVER) {
        draw_overlay("Game Over", "Press SPACE to restart");
    }
}

static void erase_cell(int x, int y) {
    Rect r;
    r.top = HEADER_H + y * CELL;
    r.left = x * CELL;
    r.bottom = r.top + CELL;
    r.right = r.left + CELL;
    EraseRect(&r);
}

static void draw_food(void) {
    Rect fr;
    fr.top = HEADER_H + food_y * CELL + 3;
    fr.left = food_x * CELL + 3;
    fr.bottom = fr.top + CELL - 6;
    fr.right = fr.left + CELL - 6;
    PaintRect(&fr);
}

static void tick(void) {
    if (gstate != STATE_PLAY) return;

    dx = pending_dx; dy = pending_dy;
    int nx = sx[0] + dx;
    int ny = sy[0] + dy;

    /* wall? */
    if (nx < 0 || nx >= GRID_W || ny < 0 || ny >= GRID_H) {
        gstate = STATE_OVER;
        redraw();
        return;
    }
    Boolean ate = (nx == food_x && ny == food_y);
    int check_len = ate ? slen : (slen - 1);
    for (int i = 0; i < check_len; i++) {
        if (sx[i] == nx && sy[i] == ny) {
            gstate = STATE_OVER;
            redraw();
            return;
        }
    }

    /* Stash old tail (the cell we'll erase) before shifting. */
    int old_tail_x = sx[slen - 1];
    int old_tail_y = sy[slen - 1];

    if (ate) {
        if (slen < MAX_SNAKE) slen++;
        score += 10;
    }
    for (int i = slen - 1; i > 0; i--) { sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
    sx[0] = nx; sy[0] = ny;

    if (ate) place_food();

    /* Incremental redraw: erase old tail cell (unless we grew this tick),
     * draw new head, redraw food + status bar (score may have changed). */
    SetPort(gWindow);
    if (!ate) {
        erase_cell(old_tail_x, old_tail_y);
    } else {
        /* grew — draw new food location */
        draw_food();
        draw_status_bar();
    }
    draw_cell(sx[0], sy[0], true);
}

static void handle_key(char c) {
    if (gstate == STATE_TITLE || gstate == STATE_OVER) {
        if (c == ' ' || c == 0x0d || c == 0x03) {
            reset_game();
            gstate = STATE_PLAY;
            next_tick = TickCount() + TICK_TICKS;
            redraw();
        }
        return;
    }
    /* In-game: arrow keys (Mac arrow scancodes come through as chars 0x1c..0x1f) */
    int ndx = pending_dx, ndy = pending_dy;
    if (c == 0x1c || c == 'a' || c == 'A') { ndx = -1; ndy = 0; }
    else if (c == 0x1d || c == 'd' || c == 'D') { ndx = 1;  ndy = 0; }
    else if (c == 0x1e || c == 'w' || c == 'W') { ndx = 0;  ndy = -1; }
    else if (c == 0x1f || c == 's' || c == 'S') { ndx = 0;  ndy = 1; }
    else return;
    /* Prevent 180° flip into self */
    if (ndx == -dx && ndy == -dy) return;
    pending_dx = ndx; pending_dy = ndy;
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
    /* Apple menu */
    unsigned char ap[2]; ap[0] = 1; ap[1] = 0x14;
    gAppleMenu = NewMenu(appleMenuID, ap);
    c2p("About Snake...", t); AppendMenu(gAppleMenu, t);
    c2p("-", t);              AppendMenu(gAppleMenu, t);
    AppendResMenu(gAppleMenu, 'DRVR');
    InsertMenu(gAppleMenu, 0);
    /* File */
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
        if (item == mFileNew) {
            reset_game();
            gstate = STATE_PLAY;
            next_tick = TickCount() + TICK_TICKS;
            redraw();
        } else if (item == mFileQuit) {
            gQuit = true;
        }
    }
    HiliteMenu(0);
}

int main(void) {
    init_toolbox();
    build_menus();
    Str255 wname; c2p("Snake", wname);
    gWindow = NewWindow(NULL, &kWindowBounds, wname, true,
                        documentProc, (WindowPtr)-1L, true, 0);
    SetPort(gWindow);

    reset_game();
    gstate = STATE_TITLE;
    redraw();

    EventRecord ev;
    /* Joy Bonnet steering: track cursor delta. Dominant axis steers the
     * snake. Stick centered → no delta → snake holds its heading. */
    Point lastMouse; GetMouse(&lastMouse);
    while (!gQuit) {
        SystemTask();
        if (gstate == STATE_PLAY) {
            Point mp; GetMouse(&mp);
            short ddx = mp.h - lastMouse.h;
            short ddy = mp.v - lastMouse.v;
            short adx = ddx < 0 ? -ddx : ddx;
            short ady = ddy < 0 ? -ddy : ddy;
            const short DEADZONE = 2;
            if (adx > DEADZONE || ady > DEADZONE) {
                int ndx = pending_dx, ndy = pending_dy;
                if (adx > ady) { ndx = (ddx > 0) ? 1 : -1; ndy = 0; }
                else           { ndy = (ddy > 0) ? 1 : -1; ndx = 0; }
                /* Prevent 180° flip into self */
                if (!(ndx == -dx && ndy == -dy)) {
                    pending_dx = ndx; pending_dy = ndy;
                }
            }
            lastMouse = mp;
        }
        if (gstate == STATE_PLAY && TickCount() >= next_tick) {
            tick();
            next_tick = TickCount() + TICK_TICKS;
        }
        if (GetNextEvent(everyEvent, &ev)) {
            switch (ev.what) {
            case mouseDown: {
                WindowPtr win;
                short part = FindWindow(ev.where, &win);
                if (part == inMenuBar)      do_menu(MenuSelect(ev.where));
                else if (part == inDrag)    DragWindow(win, ev.where, &qd.screenBits.bounds);
                else if (part == inGoAway && TrackGoAway(win, ev.where)) gQuit = true;
                else if (part == inContent && (gstate == STATE_TITLE || gstate == STATE_OVER)) {
                    /* Joy Bonnet A-button click in window = start new game */
                    reset_game();
                    gstate = STATE_PLAY;
                    next_tick = TickCount() + TICK_TICKS;
                    redraw();
                    GetMouse(&lastMouse);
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
                redraw();
                EndUpdate(win);
                break;
            }
            }
        }
    }
    return 0;
}

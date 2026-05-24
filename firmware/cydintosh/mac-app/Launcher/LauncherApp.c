/* Launcher — boot-time app picker for the cyd-mac deck.
 *
 * Replaces (or supplements) the System 3 Finder for handheld use. Big
 * tappable buttons in a 3-column grid, joystick navigates, A-button or
 * Cmd-Return launches the selected app. When the launched app quits, the
 * System loads the boot Finder (us, if installed as Finder) again — so
 * the user bounces back into Launcher automatically.
 *
 * App list is hardcoded against what we hcopy into the disk image. Each
 * entry: (display name, HFS filename, FSSpec at volume root).
 */

#include <Devices.h>
#include <Errors.h>
#include <Events.h>
#include <Files.h>
#include <Fonts.h>
#include <Memory.h>
#include <Menus.h>
#include <OSUtils.h>
#include <Processes.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Sound.h>
#include <Types.h>
#include <Windows.h>

#include <stdio.h>
#include <string.h>

#define WIN_W 320
#define WIN_H 220   /* below menu bar */

#define GRID_COLS 3
#define GRID_ROWS 3
#define TILE_PAD  4
#define TITLE_H   24

typedef struct {
    const char *display;   /* shown on the tile */
    const char *filename;  /* HFS name to launch */
} AppEntry;

static const AppEntry kApps[] = {
    { "Writer",       "Writer"       },
    { "Scratch",      "Scratch"      },
    { "Pong",         "Pong"         },
    { "Snake",        "Snake"        },
    { "Fleet",        "FleetStatus"  },
    { "Calc",         "Calculator"   },  /* may not exist; launch fails gracefully */
    { "Notes",        "Note Pad"     },  /* DA — same: fails gracefully if absent */
    { "Control",      "Control Panel"},
    { "About",        ""             },  /* sentinel: shows an info screen */
};
#define APP_COUNT (sizeof(kApps) / sizeof(kApps[0]))

static WindowPtr gWindow;
static int       gSelected = 0;
static Rect      gTiles[APP_COUNT];

static void c2p(const char *src, StringPtr dst) {
    int n = 0;
    while (src[n] && n < 255) { dst[n + 1] = (unsigned char)src[n]; n++; }
    dst[0] = (unsigned char)n;
}

/* === Layout === */

static void compute_tiles(void) {
    Rect b = (*gWindow).portRect;
    short grid_top    = TITLE_H + TILE_PAD;
    short grid_left   = TILE_PAD;
    short grid_right  = b.right - TILE_PAD;
    short grid_bottom = b.bottom - TILE_PAD;
    short tile_w = (grid_right - grid_left - (GRID_COLS - 1) * TILE_PAD) / GRID_COLS;
    short tile_h = (grid_bottom - grid_top - (GRID_ROWS - 1) * TILE_PAD) / GRID_ROWS;
    for (int i = 0; i < (int)APP_COUNT; i++) {
        int r = i / GRID_COLS;
        int c = i % GRID_COLS;
        SetRect(&gTiles[i],
                grid_left + c * (tile_w + TILE_PAD),
                grid_top  + r * (tile_h + TILE_PAD),
                grid_left + c * (tile_w + TILE_PAD) + tile_w,
                grid_top  + r * (tile_h + TILE_PAD) + tile_h);
    }
}

/* === Drawing === */

static void draw_tile(int i, Boolean selected) {
    SetPort(gWindow);
    Rect r = gTiles[i];
    EraseRect(&r);
    if (selected) {
        PenSize(2, 2);
        FrameRect(&r);
        PenSize(1, 1);
    } else {
        FrameRect(&r);
    }
    Str255 p; c2p(kApps[i].display, p);
    TextSize(12);
    TextFace(bold);
    short tw = StringWidth(p);
    MoveTo(r.left + (r.right - r.left - tw) / 2,
           r.top + (r.bottom - r.top + 8) / 2);
    DrawString(p);
    TextFace(0);
}

static void draw_title(void) {
    SetPort(gWindow);
    Rect tr;
    SetRect(&tr, 0, 0, (*gWindow).portRect.right, TITLE_H);
    EraseRect(&tr);
    TextSize(14);
    TextFace(bold);
    Str255 p; c2p("cyd-mac deck", p);
    short tw = StringWidth(p);
    MoveTo((tr.right - tw) / 2, 17);
    DrawString(p);
    TextFace(0);
    /* underline */
    MoveTo(0, TITLE_H - 1);
    LineTo(tr.right, TITLE_H - 1);
}

static void redraw_all(void) {
    SetPort(gWindow);
    EraseRect(&(*gWindow).portRect);
    draw_title();
    for (int i = 0; i < (int)APP_COUNT; i++) {
        draw_tile(i, i == gSelected);
    }
}

/* === Launching === */

static void show_about(void) {
    SetPort(gWindow);
    Rect cover = (*gWindow).portRect;
    cover.top = TITLE_H;
    EraseRect(&cover);
    TextSize(10);
    short y = TITLE_H + 20;
    const char *lines[] = {
        "cyd-mac portable Mac deck",
        "",
        "Stick + A button = navigate",
        "A = launch / click",
        "Cmd-Q to quit any app",
        "",
        "Click to return to grid",
        NULL
    };
    for (int i = 0; lines[i]; i++) {
        Str255 p; c2p(lines[i], p);
        short tw = StringWidth(p);
        MoveTo(((*gWindow).portRect.right - tw) / 2, y);
        DrawString(p);
        y += 14;
    }
    /* Wait for any click, then redraw grid. */
    EventRecord ev;
    while (1) {
        SystemTask();
        if (GetNextEvent(mDownMask | keyDownMask, &ev)) break;
    }
    redraw_all();
}

/* System 3-era _Launch trap. Takes a 34-byte block: vRefNum (2) + Str31
 * filename (32). Does not return on success — the caller is replaced. */
typedef struct {
    short vRefNum;
    Str31 name;
} OldLaunchBlock;

static OSErr old_launch(StringPtr appName, short vRefNum) {
    OldLaunchBlock blk;
    blk.vRefNum = vRefNum;
    int n = appName[0]; if (n > 31) n = 31;
    blk.name[0] = (unsigned char)n;
    BlockMove(&appName[1], &blk.name[1], n);
    register OSErr result asm("d0");
    asm volatile (
        "move.l %1, %%a0\n\t"
        ".short 0xA9F2"
        : "=r"(result)
        : "r"(&blk)
        : "a0", "memory"
    );
    return result;
}

static void launch_index(int i) {
    if (i < 0 || i >= (int)APP_COUNT) return;
    if (kApps[i].filename[0] == 0) { show_about(); return; }

    Str255 pname; c2p(kApps[i].filename, pname);
    /* vRefNum 0 = default volume (boot disk). System looks up the file at
     * the volume root by name. If not found, _Launch returns an error
     * (typically -43 fnfErr) and our process continues. On success, this
     * call never returns — caller is unloaded. */
    SetPort(gWindow);
    Rect r = gTiles[i];
    InvertRect(&r);
    OSErr err = old_launch(pname, 0);
    InvertRect(&r);
    /* Reached only on failure. Briefly flash + restore. */
    SysBeep(4);
    redraw_all();
    (void)err;
}

/* === Input === */

static void select_delta(int dcol, int drow) {
    int r = gSelected / GRID_COLS;
    int c = gSelected % GRID_COLS;
    c += dcol; r += drow;
    if (c < 0) c = GRID_COLS - 1;
    if (c >= GRID_COLS) c = 0;
    if (r < 0) r = GRID_ROWS - 1;
    if (r >= GRID_ROWS) r = 0;
    int idx = r * GRID_COLS + c;
    if (idx >= (int)APP_COUNT) idx = (int)APP_COUNT - 1;
    int old = gSelected;
    gSelected = idx;
    draw_tile(old, false);
    draw_tile(gSelected, true);
}

static int tile_at_point(Point p) {
    for (int i = 0; i < (int)APP_COUNT; i++) {
        if (PtInRect(p, &gTiles[i])) return i;
    }
    return -1;
}

/* === Toolbox boot === */

static void init_toolbox(void) {
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    InitDialogs(0L);
    InitCursor();
    FlushEvents(everyEvent, 0);
}

int main(void) {
    init_toolbox();
    /* No menu bar — Launcher owns the whole screen. We still draw a thin
     * pseudo-title at the top of our window. The System menu bar is hidden
     * by drawing over the full content area. */

    Str255 wname; c2p("Launcher", wname);
    /* Window covers the entire screen including the menu bar — we use
     * plainDBox so there's no chrome to mouse-grab and no title to draw. */
    Rect wb;
    SetRect(&wb, 0, 0, WIN_W, WIN_H + 20);
    gWindow = NewWindow(NULL, &wb, wname, true,
                        plainDBox, (WindowPtr)-1L, false, 0);
    SetPort(gWindow);
    compute_tiles();
    redraw_all();

    /* Joystick: mouse-delta direction picks tile (debounced). Same pattern
     * as Snake. */
    Point lastMouse; GetMouse(&lastMouse);
    long lastNavTick = 0;

    EventRecord ev;
    while (1) {
        SystemTask();
        /* Joy-stick navigation between A-button presses. */
        Point mp; GetMouse(&mp);
        short ddx = mp.h - lastMouse.h;
        short ddy = mp.v - lastMouse.v;
        short adx = ddx < 0 ? -ddx : ddx;
        short ady = ddy < 0 ? -ddy : ddy;
        const short DEAD = 6;
        long now = TickCount();
        if ((adx > DEAD || ady > DEAD) && now - lastNavTick > 12) {
            if (adx > ady) select_delta(ddx > 0 ? 1 : -1, 0);
            else           select_delta(0, ddy > 0 ? 1 : -1);
            lastNavTick = now;
            lastMouse = mp;
        }

        if (GetNextEvent(everyEvent, &ev)) {
            switch (ev.what) {
            case mouseDown: {
                Point p = ev.where;
                GlobalToLocal(&p);
                int hit = tile_at_point(p);
                if (hit >= 0) { gSelected = hit; redraw_all(); launch_index(hit); }
                else          { SysBeep(1); }
                GetMouse(&lastMouse);
                break;
            }
            case keyDown:
            case autoKey: {
                char c = ev.message & charCodeMask;
                if (c == 0x0d || c == 0x03 || c == ' ') {
                    launch_index(gSelected);
                } else if (c == 0x1c) select_delta(-1, 0);
                else if (c == 0x1d)   select_delta(+1, 0);
                else if (c == 0x1e)   select_delta(0, -1);
                else if (c == 0x1f)   select_delta(0, +1);
                /* No Cmd-Q — Launcher doesn't quit. */
                break;
            }
            case updateEvt: {
                WindowPtr win = (WindowPtr)ev.message;
                BeginUpdate(win);
                if (win == gWindow) { SetPort(win); redraw_all(); }
                EndUpdate(win);
                break;
            }
            }
        }
    }
    /* Never reached. */
}

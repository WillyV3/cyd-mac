/*
 * FleetStatusApp — cydintosh fleet status viewer
 *
 * Polls CMD_GET_FLEET via IPC every 5s. The data source is chip's
 * fleet_thread (bridge.py), which TCP-probes each Tailscale host
 * every 30s and pushes a snapshot to the CYD as an "F" UDP packet.
 */

#include <Devices.h>
#include <Dialogs.h>
#include <Events.h>
#include <Fonts.h>
#include <Memory.h>
#include <Menus.h>
#include <Quickdraw.h>
#include <Strings.h>
#include <TextEdit.h>
#include <Windows.h>
#include <string.h>

#include "../common/esp_ipc.h"

#define appleMenuID 1
#define fileMenuID  2

#define mAppleAbout 1
#define mFileQuit   1

#define HOST_COUNT_MAX 8

typedef struct {
    char name[16];
    char status; /* 'U' up, 'D' down, '?' unknown */
} FleetHost;

static FleetHost hosts[HOST_COUNT_MAX];
static int       host_count = 0;
/* Map known hostnames to short role labels for the Fleet display.
 * Edit for your own fleet — leave empty entries return "". */
static const char *role_for(const char *name) {
    if (strcmp(name, "chip") == 0)     return "CYD bridge";
    /* example: if (strcmp(name, "homelab") == 0) return "prod / dev"; */
    return "";
}

static void poll_fleet(void) {
    uint8_t empty = 0;
    ipc_send_command(CMD_GET_FLEET, 0, &empty);
    uint8_t len;
    uint8_t data[254];
    if (ipc_get_response(&len, data, sizeof(data)) != 0 || len == 0) return;
    int pos = 0;
    int count = data[pos++];
    if (count > HOST_COUNT_MAX) count = HOST_COUNT_MAX;
    host_count = 0;
    for (int i = 0; i < count && pos < len; i++) {
        int name_start = pos;
        while (pos < len && data[pos] != '\0') pos++;
        int nl = pos - name_start;
        if (pos >= len) break;
        pos++; /* skip NUL */
        if (pos >= len) break;
        char st = (char)data[pos++];
        if (nl > 15) nl = 15;
        memcpy(hosts[host_count].name, &data[name_start], nl);
        hosts[host_count].name[nl] = '\0';
        hosts[host_count].status = st;
        host_count++;
    }
}

static WindowPtr mainWindow;
static MenuHandle appleMenu, fileMenu;
static Rect windowRect = {30, 4, 232, 316}; /* landscape: 312w x 202h */

static void ctopstr(char *s) {
    int len = strlen(s);
    if (len > 255) len = 255;
    memmove(s + 1, s, len);
    s[0] = (unsigned char)len;
}

static void draw_centered_title(const char *t, int y) {
    char buf[64];
    int w;
    strcpy(buf, t);
    ctopstr(buf);
    TextSize(12);
    TextFace(bold);
    w = StringWidth((StringPtr)buf);
    MoveTo((windowRect.right - windowRect.left - w) / 2, y);
    DrawString((StringPtr)buf);
    TextFace(0);
}

static void draw_line_at(const char *s, int x, int y) {
    char buf[64];
    strcpy(buf, s);
    ctopstr(buf);
    MoveTo(x, y);
    DrawString((StringPtr)buf);
}

static int g_scroll = 0;        /* first visible row index */
#define ROWS_VISIBLE 8
#define ROW_HEIGHT   18

static void draw_window(void) {
    int i;
    int y;
    int width = windowRect.right - windowRect.left;
    int height = windowRect.bottom - windowRect.top;
    Rect r;

    SetPort(mainWindow);
    EraseRect(&mainWindow->portRect);

    int up_count = 0;
    for (i = 0; i < host_count; i++) if (hosts[i].status == 'U') up_count++;

    /* header bar with subtle shaded box */
    r.top = 0; r.left = 0; r.bottom = 22; r.right = width;
    PaintRect(&r);

    /* invert text in the bar */
    TextMode(srcXor); /* draw white on black */
    TextSize(12);
    TextFace(bold);
    {
        /* "Fleet  N/M up" without stdio. */
        char title[24];
        int t = 0;
        const char *prefix = "Fleet  ";
        while (prefix[t] && t < 22) { title[t] = prefix[t]; t++; }
        if (up_count >= 10) title[t++] = '0' + (up_count / 10);
        title[t++] = '0' + (up_count % 10);
        title[t++] = '/';
        if (host_count >= 10) title[t++] = '0' + (host_count / 10);
        title[t++] = '0' + (host_count % 10);
        title[t++] = ' '; title[t++] = 'u'; title[t++] = 'p';
        char p[26];
        memcpy(p + 1, title, t); p[0] = (unsigned char)t;
        int w = StringWidth((StringPtr)p);
        MoveTo((width - w) / 2, 15);
        DrawString((StringPtr)p);
    }
    TextFace(0);
    TextMode(srcOr);

    /* host rows */
    TextSize(9);
    if (host_count == 0) {
        draw_line_at("(waiting for first push from chip...)", 10, 50);
        TextSize(9); TextFace(italic);
        draw_line_at("first packet arrives ~30s after bridge restart", 10, 65);
        TextFace(0);
        return;
    }

    int end = g_scroll + ROWS_VISIBLE;
    if (end > host_count) end = host_count;
    y = 38;
    for (i = g_scroll; i < end; i++, y += ROW_HEIGHT) {
        Boolean up = (hosts[i].status == 'U');

        /* left status pill: filled circle for up, ring for down */
        r.top = y - 9; r.left = 8; r.bottom = y - 1; r.right = 16;
        if (up) PaintOval(&r);
        else    FrameOval(&r);

        /* host name */
        TextFace(up ? 0 : 0); /* normal weight either way; we use color via pill */
        draw_line_at(hosts[i].name, 22, y);

        /* role text faded slightly with italic */
        TextFace(italic);
        const char *role = role_for(hosts[i].name);
        draw_line_at(role, 110, y);
        TextFace(0);

        /* status word right-aligned-ish */
        if (up) draw_line_at("up",   210, y);
        else    draw_line_at("DOWN", 210, y);

        /* faint hairline between rows */
        if (i + 1 < end) {
            MoveTo(8, y + 4);
            PenPat(&qd.gray);
            LineTo(width - 8, y + 4);
            PenNormal();
        }
    }

    /* scroll indicators if needed */
    TextSize(9);
    if (g_scroll > 0) {
        MoveTo(width - 16, 36);
        DrawString("\p\x18"); /* up arrow */
    }
    if (end < host_count) {
        MoveTo(width - 16, height - 16);
        DrawString("\p\x19"); /* down arrow */
    }

    /* footer: source attribution */
    TextSize(9);
    TextFace(italic);
    draw_line_at("via chip @ tailnet", 10, height - 6);
    TextFace(0);
}

static void scroll_by(int dy) {
    int max_scroll = host_count - ROWS_VISIBLE;
    if (max_scroll < 0) max_scroll = 0;
    g_scroll += dy;
    if (g_scroll < 0) g_scroll = 0;
    if (g_scroll > max_scroll) g_scroll = max_scroll;
    InvalRect(&mainWindow->portRect);
}

static void init_toolbox(void) {
    MaxApplZone();
    MoreMasters();
    MoreMasters();
    InitGraf(&qd.thePort);
    InitFonts();
    FlushEvents(everyEvent, 0);
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
}

static void setup_menus(void) {
    appleMenu = NewMenu(appleMenuID, "\p\x14"); /* apple symbol char 14 */
    AppendMenu(appleMenu, "\pAbout FleetStatus...");
    AppendMenu(appleMenu, "\p(-");
    AppendResMenu(appleMenu, 'DRVR');
    InsertMenu(appleMenu, 0);

    fileMenu = NewMenu(fileMenuID, "\pFile");
    AppendMenu(fileMenu, "\pQuit/Q");
    InsertMenu(fileMenu, 0);

    DrawMenuBar();
}

static void handle_menu(long mResult) {
    int menuID = HiWord(mResult);
    int itemID = LoWord(mResult);

    if (menuID == appleMenuID) {
        if (itemID == mAppleAbout) {
            Alert(128, NULL);
        } else {
            Str255 name;
            GetMenuItemText(appleMenu, itemID, name);
            OpenDeskAcc(name);
        }
    } else if (menuID == fileMenuID) {
        if (itemID == mFileQuit) {
            HiliteMenu(0);
            ExitToShell();
        }
    }
    HiliteMenu(0);
}

void main(void) {
    EventRecord ev;
    WindowPtr whichWin;

    init_toolbox();
    setup_menus();

    mainWindow = NewWindow(NULL, &windowRect, "\pFleet",
                           true, documentProc, (WindowPtr)-1, true, 0);
    if (mainWindow == NULL) ExitToShell();
    SetPort(mainWindow);
    poll_fleet();
    draw_window();

    long next_poll = TickCount() + 300; /* 60 ticks/sec → 5s */

    for (;;) {
        SystemTask();
        if (TickCount() >= next_poll) {
            int prev = host_count;
            poll_fleet();
            /* Repaint if count changed or any status flipped — simplest:
             * just repaint if we got any data this cycle. */
            if (host_count > 0) {
                InvalRect(&mainWindow->portRect);
            }
            next_poll = TickCount() + 300;
            (void)prev;
        }
        if (GetNextEvent(everyEvent, &ev)) {
            switch (ev.what) {
            case mouseDown: {
                short part = FindWindow(ev.where, &whichWin);
                if (part == inMenuBar) {
                    handle_menu(MenuSelect(ev.where));
                } else if (part == inDrag && whichWin == mainWindow) {
                    Rect dragRect = qd.screenBits.bounds;
                    DragWindow(mainWindow, ev.where, &dragRect);
                } else if (part == inGoAway && whichWin == mainWindow) {
                    if (TrackGoAway(mainWindow, ev.where)) ExitToShell();
                }
                break;
            }
            case keyDown:
            case autoKey: {
                char c = ev.message & charCodeMask;
                if (ev.modifiers & cmdKey) {
                    if (c == 'q' || c == 'Q') ExitToShell();
                    else handle_menu(MenuKey(c));
                } else {
                    /* Mac arrow keys come through as 0x1c..0x1f. */
                    if (c == 0x1e || c == 'k') scroll_by(-1);      /* up */
                    else if (c == 0x1f || c == 'j') scroll_by(1);  /* down */
                    else if (c == ' ') scroll_by(ROWS_VISIBLE);     /* space = page */
                }
                break;
            }
            case updateEvt:
                if ((WindowPtr)ev.message == mainWindow) {
                    BeginUpdate(mainWindow);
                    draw_window();
                    EndUpdate(mainWindow);
                }
                break;
            case activateEvt:
                break;
            }
        }
    }
}

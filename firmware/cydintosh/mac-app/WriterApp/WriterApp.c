/*
 * WriterApp — minimal TextEdit-based writing app for cydintosh.
 *
 * Fills the landscape screen (320x240) with a single document window.
 * Persists nothing for v1: text lives in memory, reset on relaunch.
 */

#include <Devices.h>
#include <Dialogs.h>
#include <Events.h>
#include <Fonts.h>
#include <Menus.h>
#include <Memory.h>
#include <Quickdraw.h>
#include <TextEdit.h>
#include <ToolUtils.h>
#include <Windows.h>
#include <string.h>

#include "../common/esp_ipc.h"

#define appleMenuID 1
#define fileMenuID  2
#define editMenuID  3

#define mAppleAbout 1
#define mFileNew    1
#define mFileOpen   2
#define mFileSave   4
#define mFileSaveAs 5
#define mFileQuit   7
#define mEditUndo   1
#define mEditCut    3
#define mEditCopy   4
#define mEditPaste  5
#define mEditClear  6
#define mEditAll    8

#define kWriterCreator 'WRTR'
#define kWriterType    'TEXT'

#define kNameDialogID    128
#define kNameItemEdit    4
#define kOpenDialogID     129
#define kOpenCancel       1
#define kOpenFirstSlot    3
#define kOpenSlotCount    9
#define IPC_CHUNK 240

static WindowPtr  gWindow;
static TEHandle   gTE;
static MenuHandle gAppleMenu, gFileMenu, gEditMenu;
static Boolean    gQuit;
static Boolean    gHasFile;
static Boolean    gDirty;     /* true if doc has unsaved changes */
static long       gLastTELen; /* last seen TE length, for dirty detection */
static Str63      gFileName;  /* current document name (Pascal) */

/* CYD is 320x240 landscape; Mac menubar reserves top 20px. Leave 1px frame. */
static Rect kWindowBounds = {21, 1, 239, 319};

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
    Handle mbar = GetNewMBar(128);
    if (mbar == NULL) return;
    SetMenuBar(mbar);
    DisposeHandle(mbar);
    gAppleMenu = GetMenuHandle(appleMenuID);
    gFileMenu  = GetMenuHandle(fileMenuID);
    gEditMenu  = GetMenuHandle(editMenuID);
    if (gAppleMenu) AppendResMenu(gAppleMenu, 'DRVR');
    DrawMenuBar();
}

static void c2p(const char *src, StringPtr dst) {
    int n = 0;
    while (src[n] && n < 255) { dst[n + 1] = (unsigned char)src[n]; n++; }
    dst[0] = (unsigned char)n;
}

static void set_window_title(StringPtr name) {
    Str255 t;
    int p = 1;
    if (gDirty) { t[p++] = 0xa5; /* bullet */ t[p++] = ' '; }
    if (name && name[0] > 0) {
        for (int i = 1; i <= name[0] && p < 255; i++) t[p++] = name[i];
    } else {
        const char *u = "Untitled";
        for (int i = 0; u[i] && p < 255; i++) t[p++] = u[i];
    }
    t[0] = (unsigned char)(p - 1);
    SetWTitle(gWindow, t);
}

static void mark_dirty(Boolean d) {
    if (gDirty == d) return;
    gDirty = d;
    set_window_title(gHasFile ? gFileName : NULL);
}

/* Called after each event tick — TE length change is the cheap dirty signal. */
static void check_dirty(void) {
    long n = (**gTE).teLength;
    if (n != gLastTELen) {
        gLastTELen = n;
        mark_dirty(true);
    }
}

/* === IPC file I/O === */

static int ipc_save(StringPtr pname, const char *body, long len) {
    /* Chunk through CMD_FILE_WRITE; offset 0 truncates, subsequent append. */
    uint8_t buf[254];
    uint8_t namelen = pname[0];
    long off = 0;
    while (off < len || off == 0) {
        long this_len = len - off;
        if (this_len > IPC_CHUNK) this_len = IPC_CHUNK;
        buf[0] = namelen;
        memcpy(&buf[1], &pname[1], namelen);
        buf[1 + namelen]     = (uint8_t)((off >> 24) & 0xff);
        buf[1 + namelen + 1] = (uint8_t)((off >> 16) & 0xff);
        buf[1 + namelen + 2] = (uint8_t)((off >> 8) & 0xff);
        buf[1 + namelen + 3] = (uint8_t)( off & 0xff);
        if (this_len > 0) {
            memcpy(&buf[1 + namelen + 4], body + off, this_len);
        }
        ipc_send_command(CMD_FILE_WRITE, (uint8_t)(1 + namelen + 4 + this_len), buf);
        uint8_t rlen;
        uint8_t rdata[254];
        if (ipc_get_response(&rlen, rdata, sizeof(rdata)) != 0) return -1;
        off += this_len;
        if (this_len == 0) break;
    }
    return 0;
}

static long ipc_open_size(StringPtr pname) {
    uint8_t buf[80];
    uint8_t namelen = pname[0];
    buf[0] = namelen;
    memcpy(&buf[1], &pname[1], namelen);
    ipc_send_command(CMD_FILE_OPEN, (uint8_t)(1 + namelen), buf);
    uint8_t rlen, rdata[254];
    if (ipc_get_response(&rlen, rdata, sizeof(rdata)) != 0 || rlen < 4) return -1;
    return ((long)rdata[0] << 24) | ((long)rdata[1] << 16) |
           ((long)rdata[2] << 8)  | (long)rdata[3];
}

static int ipc_load(StringPtr pname, Handle h, long *out_len) {
    long total = ipc_open_size(pname);
    if (total < 0) return -1;
    if (total > 30000) total = 30000;
    SetHandleSize(h, total);
    if (MemError() != noErr) return -1;
    HLock(h);
    long off = 0;
    uint8_t buf[80];
    uint8_t namelen = pname[0];
    while (off < total) {
        buf[0] = namelen;
        memcpy(&buf[1], &pname[1], namelen);
        buf[1 + namelen]     = (uint8_t)((off >> 24) & 0xff);
        buf[1 + namelen + 1] = (uint8_t)((off >> 16) & 0xff);
        buf[1 + namelen + 2] = (uint8_t)((off >> 8) & 0xff);
        buf[1 + namelen + 3] = (uint8_t)( off & 0xff);
        ipc_send_command(CMD_FILE_READ, (uint8_t)(1 + namelen + 4), buf);
        uint8_t rlen, rdata[254];
        if (ipc_get_response(&rlen, rdata, sizeof(rdata)) != 0) { HUnlock(h); return -1; }
        if (rlen == 0) break;
        memcpy(*h + off, rdata, rlen);
        off += rlen;
    }
    HUnlock(h);
    *out_len = off;
    return 0;
}

/* === Dialogs === */

/* Pop a modal dialog with one editable text item. Returns true if user
 * hit OK with a non-empty name. */
static Boolean prompt_name(StringPtr defaultName, StringPtr outName) {
    DialogPtr d = GetNewDialog(kNameDialogID, NULL, (WindowPtr)-1L);
    if (!d) return false;
    short type; Handle h; Rect r;
    GetDialogItem(d, kNameItemEdit, &type, &h, &r);
    SetDialogItemText(h, defaultName);
    SelectDialogItemText(d, kNameItemEdit, 0, 32767);
    ShowWindow(d);
    short hit;
    do { ModalDialog(NULL, &hit); } while (hit != 1 && hit != 2);
    Boolean ok = (hit == 1);
    if (ok) {
        GetDialogItemText(h, outName);
        if (outName[0] == 0) ok = false;
    }
    DisposeDialog(d);
    return ok;
}

/* Fetch file list as NUL-separated names and an array of Pascal names. */
static uint8_t gFileBuf[254];
static uint8_t gFileBufLen;
static Str63   gFileNames[kOpenSlotCount];
static int     gFileCount;

static void fetch_file_list(void) {
    uint8_t junk = 0;
    ipc_send_command(CMD_FILE_LIST, 0, &junk);
    if (ipc_get_response(&gFileBufLen, gFileBuf, sizeof(gFileBuf)) != 0) gFileBufLen = 0;
    gFileCount = 0;
    int i = 0;
    while (i < gFileBufLen && gFileCount < kOpenSlotCount) {
        int start = i;
        while (i < gFileBufLen && gFileBuf[i] != '\0') i++;
        int nl = i - start;
        if (nl > 0) {
            int copy = nl > 63 ? 63 : nl;
            memcpy(gFileNames[gFileCount] + 1, &gFileBuf[start], copy);
            gFileNames[gFileCount][0] = (unsigned char)copy;
            gFileCount++;
        }
        if (i < gFileBufLen) i++;
    }
}

/* Show a dialog with one button per saved file. Click a button → return
 * that file. Returns true with selection in outName. */
static Boolean prompt_pick(StringPtr outName) {
    fetch_file_list();

    DialogPtr d = GetNewDialog(kOpenDialogID, NULL, (WindowPtr)-1L);
    if (!d) return false;

    /* Label N slot buttons, hide the rest. */
    for (int i = 0; i < kOpenSlotCount; i++) {
        short type; Handle h; Rect r;
        GetDialogItem(d, kOpenFirstSlot + i, &type, &h, &r);
        if (i < gFileCount) {
            SetControlTitle((ControlHandle)h, gFileNames[i]);
        } else {
            HideDialogItem(d, kOpenFirstSlot + i);
        }
    }

    ShowWindow(d);
    short hit;
    for (;;) {
        ModalDialog(NULL, &hit);
        if (hit == kOpenCancel) break;
        if (hit >= kOpenFirstSlot && hit < kOpenFirstSlot + gFileCount) break;
    }
    Boolean ok = false;
    if (hit >= kOpenFirstSlot && hit < kOpenFirstSlot + gFileCount) {
        int idx = hit - kOpenFirstSlot;
        BlockMove(gFileNames[idx], outName, gFileNames[idx][0] + 1);
        ok = true;
    }
    DisposeDialog(d);
    return ok;
}


/* === Save/Open/Save As === */

static void save_with_name(StringPtr name) {
    CharsHandle text = TEGetText(gTE);
    long len = (**gTE).teLength;
    HLock((Handle)text);
    int rc = ipc_save(name, *text, len);
    HUnlock((Handle)text);
    if (rc != 0) { SysBeep(2); return; }
    BlockMove(name, gFileName, name[0] + 1);
    gHasFile = true;
    mark_dirty(false);
    gLastTELen = len;
    set_window_title(gFileName);
}

static void do_save_as(void) {
    Str255 dflt, picked;
    if (gHasFile && gFileName[0] > 0) BlockMove(gFileName, dflt, gFileName[0] + 1);
    else                              c2p("Untitled", dflt);
    if (!prompt_name(dflt, picked)) return;
    save_with_name(picked);
}

static void do_save(void) {
    if (!gHasFile) { do_save_as(); return; }
    save_with_name(gFileName);
}

static void do_open(void) {
    Str255 picked;
    if (!prompt_pick(picked)) return;
    Handle h = NewHandle(0);
    if (!h) { SysBeep(2); return; }
    long len;
    if (ipc_load(picked, h, &len) != 0) {
        DisposeHandle(h); SysBeep(2); return;
    }
    HLock(h);
    TESetSelect(0, 32767, gTE);
    TEDelete(gTE);
    TEInsert(*h, len, gTE);
    TESetSelect(0, 0, gTE);
    HUnlock(h);
    DisposeHandle(h);
    BlockMove(picked, gFileName, picked[0] + 1);
    gHasFile = true;
    mark_dirty(false);
    gLastTELen = (**gTE).teLength;
    set_window_title(gFileName);
    InvalRect(&gWindow->portRect);
}

static void do_new(void) {
    TESetSelect(0, 32767, gTE);
    TEDelete(gTE);
    gHasFile = false;
    gFileName[0] = 0;
    mark_dirty(false);
    gLastTELen = 0;
    set_window_title(NULL);
    InvalRect(&gWindow->portRect);
}

static void open_window(void) {
    gWindow = NewWindow(NULL, &kWindowBounds, "\pWriter", true,
                        documentProc, (WindowPtr)-1L, true, 0);
    SetPort(gWindow);
    TextFont(4); /* monaco — fixed-width, more text-editor-feeling */
    TextSize(9);

    /* Text edit rect: small inset for breathing room. */
    Rect dest = gWindow->portRect;
    InsetRect(&dest, 4, 2);
    gTE = TENew(&dest, &dest);
    TEAutoView(true, gTE);
    TEActivate(gTE);
}

static void do_menu(long sel) {
    short menu = HiWord(sel);
    short item = LoWord(sel);
    switch (menu) {
    case appleMenuID:
        if (item != mAppleAbout) {
            Str255 daName;
            GetMenuItemText(gAppleMenu, item, daName);
            OpenDeskAcc(daName);
            SetPort(gWindow);
        }
        break;
    case fileMenuID:
        switch (item) {
        case mFileNew:    do_new();     break;
        case mFileOpen:   do_open();    break;
        case mFileSave:   do_save();    break;
        case mFileSaveAs: do_save_as(); break;
        case mFileQuit:   gQuit = true; break;
        }
        break;
    case editMenuID:
        switch (item) {
        case mEditCut:   TECut(gTE);   break;
        case mEditCopy:  TECopy(gTE);  break;
        case mEditPaste: TEPaste(gTE); break;
        case mEditClear: TEDelete(gTE);break;
        case mEditAll:   TESetSelect(0, 32767, gTE); break;
        }
        break;
    }
    HiliteMenu(0);
}

static void handle_mouse(EventRecord *ev) {
    WindowPtr win;
    short part = FindWindow(ev->where, &win);
    switch (part) {
    case inMenuBar:
        do_menu(MenuSelect(ev->where));
        break;
    case inSysWindow:
        SystemClick(ev, win);
        break;
    case inDrag:
        DragWindow(win, ev->where, &qd.screenBits.bounds);
        break;
    case inGoAway:
        if (TrackGoAway(win, ev->where)) gQuit = true;
        break;
    case inContent: {
        Point pt = ev->where;
        GlobalToLocal(&pt);
        Boolean shift = (ev->modifiers & shiftKey) != 0;
        TEClick(pt, shift, gTE);
        break;
    }
    }
}

static void handle_key(EventRecord *ev) {
    char ch = ev->message & charCodeMask;
    if (ev->modifiers & cmdKey) {
        long sel = MenuKey(ch);
        if (HiWord(sel)) do_menu(sel);
        return;
    }
    TEKey(ch, gTE);
}

static void handle_update(EventRecord *ev) {
    WindowPtr win = (WindowPtr)ev->message;
    BeginUpdate(win);
    SetPort(win);
    EraseRect(&win->portRect);
    TEUpdate(&win->portRect, gTE);
    EndUpdate(win);
}

static void handle_activate(EventRecord *ev) {
    if (ev->modifiers & activeFlag) TEActivate(gTE);
    else                            TEDeactivate(gTE);
}

int main(void) {
    init_toolbox();
    build_menus();
    open_window();

    EventRecord ev;
    while (!gQuit) {
        SystemTask();
        TEIdle(gTE);
        if (GetNextEvent(everyEvent, &ev)) {
            switch (ev.what) {
            case mouseDown:    handle_mouse(&ev);    break;
            case keyDown:
            case autoKey:      handle_key(&ev);      break;
            case updateEvt:    handle_update(&ev);   break;
            case activateEvt:  handle_activate(&ev); break;
            }
        }
    }
    return 0;
}

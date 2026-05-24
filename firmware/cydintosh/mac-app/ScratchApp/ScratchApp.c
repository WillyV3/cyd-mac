/* Scratch — named note capture for the cyd-mac deck.
 *
 * Flow: type. Cmd-S (or SAVE button) → prompts for a name on first save,
 * subsequent saves go quietly to that same file. Cmd-O opens any prior
 * note via a click-list. Files live in chip:~/cyd-writer/,
 * sync to omarchy via syncthing.
 *
 * Robustness rules:
 *   - Empty save is a no-op (beep + status).
 *   - Save failure preserves the text (status shows FAILED).
 *   - Open/New with dirty buffer warns; Cmd-Opt-{O,N} force.
 *   - Quit with unsaved text auto-saves to <name>_unsaved or
 *     scratch_<timestamp>_unsaved if never named.
 *   - Wall clock synced from chip at startup via CMD_GET_TIME.
 */

#include <Devices.h>
#include <Dialogs.h>
#include <Events.h>
#include <Fonts.h>
#include <Memory.h>
#include <Menus.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Sound.h>
#include <TextEdit.h>
#include <Types.h>
#include <Windows.h>

#include "esp_ipc.h"

#include <stdio.h>
#include <string.h>

#define appleMenuID 1
#define fileMenuID  2
#define editMenuID  3

/* File menu items (after the resource update). */
#define mFileNew    1
#define mFileOpen   2
#define mFileSave   3
/* (item 4 is separator) */
#define mFileQuit   5

#define kNameDialogID  128
#define kNameItemOK    1
#define kNameItemCancel 2
#define kNameItemEdit  4

#define kOpenDialogID  129
#define kOpenCancel    1
#define kOpenFirstSlot 3
#define kOpenSlotCount 9

#define kDiscardDialogID 130
#define kDiscardOK       1   /* Discard */
#define kDiscardCancel   2

#define IPC_CHUNK 200

#define WIN_W 320
#define WIN_H 220
#define FOOTER_H   16
#define BUTTON_H   20
#define BUTTON_W   64
#define BUTTON_GAP 8

static WindowPtr gWindow;
static MenuHandle gAppleMenu, gFileMenu, gEditMenu;
static TEHandle  gTE;
static Boolean   gQuit       = false;
static Boolean   gDirty      = false;
static long      gLastTELen  = 0;
static Boolean   gHasFile    = false;
static Str255    gFileName;
static Rect      gTextRect;
static Rect      gSaveBtnRect;
static Rect      gNewBtnRect;
static Rect      gStatusRect;
static char      gStatus[80] = "Ready — type, then Cmd-S to save";

static void c2p(const char *src, StringPtr dst) {
    int n = 0;
    while (src[n] && n < 255) { dst[n + 1] = (unsigned char)src[n]; n++; }
    dst[0] = (unsigned char)n;
}

static void set_status(const char *s) {
    int i = 0;
    while (s[i] && i < (int)sizeof(gStatus) - 1) { gStatus[i] = s[i]; i++; }
    gStatus[i] = 0;
    SetPort(gWindow);
    EraseRect(&gStatusRect);
    MoveTo(gStatusRect.left + 4, gStatusRect.bottom - 4);
    Str255 p; c2p(gStatus, p);
    DrawString(p);
}

static void draw_button(const Rect *r, const char *label) {
    EraseRect(r);
    FrameRect(r);
    Str255 p; c2p(label, p);
    short tw = StringWidth(p);
    MoveTo(r->left + (r->right - r->left - tw) / 2,
           r->top + (r->bottom - r->top + 10) / 2);
    DrawString(p);
}

static void flash_button(const Rect *r, const char *label) {
    SetPort(gWindow);
    InvertRect(r);
    long t = TickCount();
    while (TickCount() - t < 6) { /* ~100ms */ }
    InvertRect(r);
    draw_button(r, label);
}

static void draw_buttons(void) {
    SetPort(gWindow);
    draw_button(&gNewBtnRect,  "NEW");
    draw_button(&gSaveBtnRect, "SAVE");
}

/* === IPC helpers (save/load/list/time) === */

static int ipc_save(StringPtr pname, const char *body, long len) {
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
        buf[1 + namelen + 2] = (uint8_t)((off >> 8)  & 0xff);
        buf[1 + namelen + 3] = (uint8_t)( off        & 0xff);
        if (this_len > 0) memcpy(&buf[1 + namelen + 4], body + off, this_len);
        ipc_send_command(CMD_FILE_WRITE,
                         (uint8_t)(1 + namelen + 4 + this_len), buf);
        uint8_t rlen, rdata[254];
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
        buf[1 + namelen + 2] = (uint8_t)((off >> 8)  & 0xff);
        buf[1 + namelen + 3] = (uint8_t)( off        & 0xff);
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

/* Sync wall clock from chip via CMD_GET_TIME. Silently no-op on failure
 * (filenames will fall back to Mac-epoch-from-zero in that case). */
static void sync_time_from_chip(void) {
    uint8_t junk = 0;
    ipc_send_command(CMD_GET_TIME, 0, &junk);
    uint8_t rlen, rdata[16];
    if (ipc_get_response(&rlen, rdata, sizeof(rdata)) != 0) return;
    if (rlen < 4) return;
    unsigned long mac_s =
        ((unsigned long)rdata[0] << 24) | ((unsigned long)rdata[1] << 16) |
        ((unsigned long)rdata[2] << 8)  | (unsigned long)rdata[3];
    SetDateTime(mac_s);
}

/* === filename generation === */

static void default_name(StringPtr out) {
    /* Format: note-MMDD-HHMM. Short + sortable. */
    unsigned long secs;
    GetDateTime(&secs);
    DateTimeRec d;
    SecondsToDate(secs, &d);
    char buf[24];
    sprintf(buf, "note-%02d%02d-%02d%02d", d.month, d.day, d.hour, d.minute);
    c2p(buf, out);
}

static void unsaved_name(StringPtr base, StringPtr out) {
    /* base + "_unsaved" suffix (truncate base if needed to fit in 255). */
    int max_base = 255 - 9; /* "_unsaved" = 8 chars + leading P-string len byte */
    int n = base[0] > max_base ? max_base : base[0];
    out[0] = (unsigned char)(n + 8);
    memcpy(&out[1], &base[1], n);
    memcpy(&out[1 + n], "_unsaved", 8);
}

/* === Dialogs === */

static Boolean prompt_name(StringPtr defaultName, StringPtr outName) {
    DialogPtr d = GetNewDialog(kNameDialogID, NULL, (WindowPtr)-1L);
    if (!d) return false;
    short type; Handle h; Rect r;
    GetDialogItem(d, kNameItemEdit, &type, &h, &r);
    SetDialogItemText(h, defaultName);
    SelectDialogItemText(d, kNameItemEdit, 0, 32767);
    ShowWindow(d);
    short hit;
    do { ModalDialog(NULL, &hit); } while (hit != kNameItemOK && hit != kNameItemCancel);
    Boolean ok = (hit == kNameItemOK);
    if (ok) {
        GetDialogItemText(h, outName);
        if (outName[0] == 0) ok = false;
    }
    DisposeDialog(d);
    SetPort(gWindow);
    return ok;
}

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

static Boolean prompt_pick(StringPtr outName) {
    fetch_file_list();
    if (gFileCount == 0) {
        set_status("No saved notes yet");
        SysBeep(2);
        return false;
    }
    DialogPtr d = GetNewDialog(kOpenDialogID, NULL, (WindowPtr)-1L);
    if (!d) return false;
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
    SetPort(gWindow);
    return ok;
}

/* === Core actions === */

static void mark_clean(void) {
    gDirty = false;
    gLastTELen = (**gTE).teLength;
}

static void check_dirty(void) {
    long n = (**gTE).teLength;
    if (n != gLastTELen) {
        gLastTELen = n;
        gDirty = true;
    }
}

/* Save current buffer to named file. Returns 0 on success, -1 on failure. */
static int write_to_name(StringPtr name) {
    long len = (**gTE).teLength;
    CharsHandle h = TEGetText(gTE);
    HLock((Handle)h);
    int rc = ipc_save(name, *h, len);
    HUnlock((Handle)h);
    return rc;
}

static void show_saved_status(StringPtr name) {
    char msg[80];
    char nm[64];
    int nl = name[0]; if (nl > 60) nl = 60;
    memcpy(nm, &name[1], nl); nm[nl] = 0;
    sprintf(msg, "Saved %s", nm);
    set_status(msg);
}

static void do_save_as(void) {
    if ((**gTE).teLength == 0) {
        SysBeep(2);
        set_status("Nothing to save");
        return;
    }
    Str255 dflt, picked;
    if (gHasFile && gFileName[0] > 0) BlockMove(gFileName, dflt, gFileName[0] + 1);
    else                              default_name(dflt);
    if (!prompt_name(dflt, picked)) {
        set_status("Save cancelled");
        return;
    }
    if (write_to_name(picked) != 0) {
        SysBeep(4);
        set_status("SAVE FAILED — text preserved");
        return;
    }
    BlockMove(picked, gFileName, picked[0] + 1);
    gHasFile = true;
    mark_clean();
    show_saved_status(picked);
}

static void do_save(void) {
    flash_button(&gSaveBtnRect, "SAVE");
    if (!gHasFile) { do_save_as(); return; }
    if ((**gTE).teLength == 0) {
        SysBeep(2);
        set_status("Nothing to save");
        return;
    }
    if (write_to_name(gFileName) != 0) {
        SysBeep(4);
        set_status("SAVE FAILED — text preserved");
        return;
    }
    mark_clean();
    show_saved_status(gFileName);
}

static Boolean confirm_discard(void) {
    DialogPtr d = GetNewDialog(kDiscardDialogID, NULL, (WindowPtr)-1L);
    if (!d) return true;  /* fail-open: if dialog can't load, allow the clear */
    ShowWindow(d);
    short hit;
    do { ModalDialog(NULL, &hit); }
    while (hit != kDiscardOK && hit != kDiscardCancel);
    DisposeDialog(d);
    SetPort(gWindow);
    return (hit == kDiscardOK);
}

static void do_new(Boolean force) {
    flash_button(&gNewBtnRect, "NEW");
    /* Dirty + not-forced: confirm before discarding. Saved-clean state:
     * clear silently. Force (Cmd-Opt-N): clear regardless. */
    if (gDirty && !force) {
        if (!confirm_discard()) {
            set_status("Kept current");
            return;
        }
    }
    TESetText("", 0, gTE);
    TEUpdate(&gTextRect, gTE);
    gHasFile = false;
    gFileName[0] = 0;
    mark_clean();
    set_status("Cleared — ready");
}

static void do_open(Boolean force) {
    if (gDirty && !force) {
        SysBeep(2);
        set_status("Unsaved — save first, or Cmd-Opt-O to discard");
        return;
    }
    Str255 picked;
    if (!prompt_pick(picked)) return;
    Handle h = NewHandle(0);
    if (!h) { SysBeep(4); set_status("Out of memory"); return; }
    long len;
    if (ipc_load(picked, h, &len) != 0) {
        DisposeHandle(h);
        SysBeep(4);
        set_status("LOAD FAILED");
        return;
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
    mark_clean();
    char msg[80];
    char nm[64];
    int nl = picked[0]; if (nl > 60) nl = 60;
    memcpy(nm, &picked[1], nl); nm[nl] = 0;
    sprintf(msg, "Opened %s", nm);
    set_status(msg);
}

/* On quit with unsaved text: write a backup with _unsaved suffix so the
 * user's words are never lost. If even that fails, refuse to quit. */
static Boolean attempt_quit(void) {
    if (!gDirty) return true;
    if ((**gTE).teLength == 0) return true;
    Str255 backup;
    if (gHasFile && gFileName[0] > 0) {
        unsaved_name(gFileName, backup);
    } else {
        Str255 base;
        default_name(base);
        unsaved_name(base, backup);
    }
    if (write_to_name(backup) != 0) {
        SysBeep(4);
        set_status("CAN'T SAVE — copy text by hand before closing");
        return false;
    }
    show_saved_status(backup);
    mark_clean();
    return true;
}

/* === window + menu setup === */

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

static void layout_window(void) {
    Rect content = (*gWindow).portRect;
    short bottom_btn_top = content.bottom - FOOTER_H - BUTTON_H - 4;
    SetRect(&gTextRect, 4, 4, content.right - 4, bottom_btn_top - 4);

    short bx = content.right - 4 - BUTTON_W;
    SetRect(&gSaveBtnRect, bx, bottom_btn_top,
                           bx + BUTTON_W, bottom_btn_top + BUTTON_H);
    bx -= (BUTTON_W + BUTTON_GAP);
    SetRect(&gNewBtnRect,  bx, bottom_btn_top,
                           bx + BUTTON_W, bottom_btn_top + BUTTON_H);

    SetRect(&gStatusRect, 0, content.bottom - FOOTER_H,
                          content.right, content.bottom);
}

static void redraw_all(void) {
    SetPort(gWindow);
    EraseRect(&(*gWindow).portRect);
    FrameRect(&gTextRect);
    Rect inset = gTextRect;
    InsetRect(&inset, 2, 2);
    (**gTE).destRect = inset;
    (**gTE).viewRect = inset;
    TEUpdate(&inset, gTE);
    draw_buttons();
    MoveTo(0, gStatusRect.top - 1);
    LineTo((*gWindow).portRect.right, gStatusRect.top - 1);
    set_status(gStatus);
}

static void do_menu(long sel) {
    short menu = HiWord(sel);
    short item = LoWord(sel);
    if (menu == appleMenuID) {
        if (item > 1) {
            Str255 n; GetMenuItemText(gAppleMenu, item, n);
            OpenDeskAcc(n);
            SetPort(gWindow);
        }
    } else if (menu == fileMenuID) {
        if      (item == mFileNew)  do_new(false);
        else if (item == mFileOpen) do_open(false);
        else if (item == mFileSave) do_save();
        else if (item == mFileQuit) { if (attempt_quit()) gQuit = true; }
    } else if (menu == editMenuID) {
        if (!SystemEdit(item - 1)) {
            switch (item) {
                case 3: TECut(gTE);      break;
                case 4: TECopy(gTE);     break;
                case 5: TEPaste(gTE);    break;
                case 6: TEDelete(gTE);   break;
                case 8: TESetSelect(0, 32767, gTE); break;
            }
        }
    }
    HiliteMenu(0);
}

int main(void) {
    init_toolbox();
    build_menus();

    Str255 wname; c2p("Scratch", wname);
    Rect wb = {40, 0, 40 + WIN_H, WIN_W};
    gWindow = NewWindow(NULL, &wb, wname, true,
                        documentProc, (WindowPtr)-1L, true, 0);
    SetPort(gWindow);
    layout_window();

    Rect te_inset = gTextRect;
    InsetRect(&te_inset, 2, 2);
    gTE = TENew(&te_inset, &te_inset);
    TEActivate(gTE);
    mark_clean();

    /* Sync wall clock from chip BEFORE first redraw so any status text
     * that includes a time reflects reality. Silent failure → leaves the
     * Mac at 1904-01-01 + uptime seconds (still works, just less useful). */
    sync_time_from_chip();

    redraw_all();

    EventRecord ev;
    while (!gQuit) {
        SystemTask();
        TEIdle(gTE);
        check_dirty();
        if (GetNextEvent(everyEvent, &ev)) {
            switch (ev.what) {
            case mouseDown: {
                WindowPtr win;
                short part = FindWindow(ev.where, &win);
                if (part == inMenuBar) {
                    do_menu(MenuSelect(ev.where));
                } else if (part == inDrag) {
                    DragWindow(win, ev.where, &qd.screenBits.bounds);
                } else if (part == inGoAway) {
                    if (TrackGoAway(win, ev.where) && attempt_quit()) gQuit = true;
                } else if (part == inContent && win == gWindow) {
                    Point p = ev.where;
                    GlobalToLocal(&p);
                    if (PtInRect(p, &gSaveBtnRect))     do_save();
                    else if (PtInRect(p, &gNewBtnRect)) do_new(false);
                    else if (PtInRect(p, &gTextRect))   TEClick(ev.where,
                                                            (ev.modifiers & shiftKey) != 0,
                                                            gTE);
                }
                break;
            }
            case keyDown:
            case autoKey: {
                char c = ev.message & charCodeMask;
                if (ev.modifiers & cmdKey) {
                    /* Cmd-Opt-N = force-new, Cmd-Opt-O = force-open. */
                    if (ev.modifiers & optionKey) {
                        if (c == 'n' || c == 'N')      { do_new(true);  break; }
                        if (c == 'o' || c == 'O')      { do_open(true); break; }
                    }
                    long sel = MenuKey(c);
                    if (HiWord(sel)) do_menu(sel);
                } else {
                    TEKey(c, gTE);
                }
                break;
            }
            case updateEvt: {
                WindowPtr win = (WindowPtr)ev.message;
                BeginUpdate(win);
                if (win == gWindow) {
                    SetPort(win);
                    redraw_all();
                }
                EndUpdate(win);
                break;
            }
            case activateEvt: {
                if ((WindowPtr)ev.message == gWindow) {
                    if (ev.modifiers & activeFlag) TEActivate(gTE);
                    else                            TEDeactivate(gTE);
                }
                break;
            }
            }
        }
    }
    return 0;
}

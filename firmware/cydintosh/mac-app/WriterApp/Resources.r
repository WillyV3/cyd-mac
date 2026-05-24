#include "Types.r"
#include "Icons.r"
#include "Menus.r"
#include "Processes.r"
#include "Finder.r"

resource 'ICN#' (128) {
    {
        /* 32x32 icon — pencil over page */
        $"0000000000000000"
        $"00007FFFFFFE0000"
        $"00007FFFFFFE0000"
        $"00007FFFFFFE0000"
        $"000040000002C000"
        $"00004FFFFFE2A000"
        $"00004000000295C0"
        $"00004FFFFFE2A2A0"
        $"00004000000295C0"
        $"00004FFFFFE2A000"
        $"00004000000291C0"
        $"00004FFFFFE28000"
        $"00004000000280C0"
        $"00004FFFFFE28000"
        $"00004000000200C0"
        $"00004FFFFFE20000"
        $"00004000000200C0"
        $"00004FFFFFE20000"
        $"00004000000200C0"
        $"00004FFFFFE20000"
        $"00004000000200C0"
        $"00004FFFFFE20000"
        $"00004000000200C0"
        $"00007FFFFFFE0000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000",
        $"0000000000000000"
        $"0000FFFFFFFF0000"
        $"0000FFFFFFFF0000"
        $"0000FFFFFFFF0000"
        $"0000FFFFFFFFE000"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFFFE0"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFFF000"
        $"0000FFFFFFFFFFC0"
        $"0000FFFFFFFF0000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
    }
};

resource 'FREF' (128) {
    'APPL',
    0,
    ""
};

resource 'BNDL' (128) {
    'WRTR',
    0,
    {
        'ICN#', {
            0, 128
        },
        'FREF', {
            0, 128
        }
    }
};

resource 'MENU' (1) {
    1, textMenuProc;
    allEnabled, enabled;
    apple;
    {
        "About Writer...", noIcon, noKey, noMark, plain;
        "-",               noIcon, noKey, noMark, plain;
    }
};

resource 'MENU' (2) {
    2, textMenuProc;
    allEnabled, enabled;
    "File";
    {
        "New",        noIcon, "N", noMark, plain;
        "Open...",    noIcon, "O", noMark, plain;
        "-",          noIcon, noKey, noMark, plain;
        "Save",       noIcon, "S", noMark, plain;
        "Save As...", noIcon, noKey, noMark, plain;
        "-",          noIcon, noKey, noMark, plain;
        "Quit",       noIcon, "Q", noMark, plain;
    }
};

resource 'MENU' (3) {
    3, textMenuProc;
    allEnabled, enabled;
    "Edit";
    {
        "Undo",       noIcon, "Z", noMark, plain;
        "-",          noIcon, noKey, noMark, plain;
        "Cut",        noIcon, "X", noMark, plain;
        "Copy",       noIcon, "C", noMark, plain;
        "Paste",      noIcon, "V", noMark, plain;
        "Clear",      noIcon, noKey, noMark, plain;
        "-",          noIcon, noKey, noMark, plain;
        "Select All", noIcon, "A", noMark, plain;
    }
};

resource 'MBAR' (128) {
    { 1, 2, 3 };
};

/* Save-as dialog */
resource 'DLOG' (128) {
    { 70, 60, 160, 260 },
    dBoxProc, visible, noGoAway, 0x0, 128,
    "", noAutoCenter
};

resource 'DITL' (128) {
    {
        { 56, 130, 76, 190 },  Button { enabled, "Save" };
        { 56, 60,  76, 120 },  Button { enabled, "Cancel" };
        { 8,  10,  24, 190 },  StaticText { disabled, "Save as:" };
        { 28, 10,  44, 190 },  EditText  { enabled,  "" };
    }
};

/* Open dialog — up to 9 files as clickable buttons (one per row).
 * Items: 1=Cancel, 2=header text, 3..11=file slots, 12=hint at bottom. */
resource 'DLOG' (129) {
    { 30, 35, 230, 300 },
    dBoxProc, visible, noGoAway, 0x0, 129,
    "", noAutoCenter
};

resource 'DITL' (129) {
    {
        { 175, 200, 195, 260 }, Button { enabled, "Cancel" };
        { 6,    10,  22,  260 }, StaticText { disabled, "Click a file to open:" };
        { 28,   10,  44,  260 }, Button { enabled, "" };
        { 44,   10,  60,  260 }, Button { enabled, "" };
        { 60,   10,  76,  260 }, Button { enabled, "" };
        { 76,   10,  92,  260 }, Button { enabled, "" };
        { 92,   10,  108, 260 }, Button { enabled, "" };
        { 108,  10,  124, 260 }, Button { enabled, "" };
        { 124,  10,  140, 260 }, Button { enabled, "" };
        { 140,  10,  156, 260 }, Button { enabled, "" };
        { 156,  10,  172, 260 }, Button { enabled, "" };
        { 178,  10,  194, 195 }, StaticText { disabled, "(or Cancel)" };
    }
};


resource 'STR ' (128) {
    "Writer"
};

resource 'SIZE' (-1) {
    reserved,
    acceptSuspendResumeEvents,
    reserved,
    canBackground,
    doesActivateOnFGSwitch,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    notHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved,
    reserved,
    reserved,
    192 * 1024,
    128 * 1024
};

type 'WRTR'
{
    byte;
};

resource 'WRTR' (0, sysHeap) {
    0
};

#include "Types.r"
#include "Icons.r"
#include "Menus.r"
#include "Processes.r"
#include "Finder.r"

/* 32x32 icon — lightning bolt over note card. */
resource 'ICN#' (128) {
    {
        $"0000000000000000"
        $"0007FFFFFFFE0000"
        $"0007FFFFFFFE0000"
        $"00078000000E0000"
        $"00078000000E0000"
        $"0007807F8000E000"
        $"0007800FE000E000"
        $"00078003F000E000"
        $"000780007E00E000"
        $"00078FFFFF80E000"
        $"00078FFFFF00E000"
        $"00078003F800E000"
        $"0007800FE000E000"
        $"00078003F800E000"
        $"00078001F000E000"
        $"00078000F800E000"
        $"00078000E000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"000780000000E000"
        $"0007FFFFFFFFE000"
        $"0007FFFFFFFFE000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000",
        $"0000000000000000"
        $"000FFFFFFFFF0000"
        $"000FFFFFFFFF0000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFF000"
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
    'SCRT',
    0,
    {
        'ICN#', { 0, 128 },
        'FREF', { 0, 128 }
    }
};

resource 'MENU' (1) {
    1, textMenuProc;
    allEnabled, enabled;
    apple;
    {
        "About Scratch...", noIcon, noKey, noMark, plain;
        "-",                noIcon, noKey, noMark, plain;
    }
};

resource 'MENU' (2) {
    2, textMenuProc;
    allEnabled, enabled;
    "File";
    {
        "New",        noIcon, "N", noMark, plain;
        "Open...",    noIcon, "O", noMark, plain;
        "Save",       noIcon, "S", noMark, plain;
        "-",          noIcon, noKey, noMark, plain;
        "Quit",       noIcon, "Q", noMark, plain;
    }
};

/* Save-as dialog — name prompt. */
resource 'DLOG' (128) {
    { 70, 60, 160, 260 },
    dBoxProc, visible, noGoAway, 0x0, 128,
    "", noAutoCenter
};

resource 'DITL' (128) {
    {
        { 56, 130, 76, 190 },  Button     { enabled, "Save" };
        { 56, 60,  76, 120 },  Button     { enabled, "Cancel" };
        { 8,  10,  24, 190 },  StaticText { disabled, "Name this note:" };
        { 28, 10,  44, 190 },  EditText   { enabled,  "" };
    }
};

/* Discard-confirmation dialog for Cmd-N when buffer is dirty. */
resource 'DLOG' (130) {
    { 70, 60, 170, 280 },
    dBoxProc, visible, noGoAway, 0x0, 130,
    "", noAutoCenter
};

resource 'DITL' (130) {
    {
        { 64, 152, 84, 212 },  Button     { enabled, "Discard" };
        { 64, 14,  84,  74 },  Button     { enabled, "Cancel" };
        { 8,  10,  56, 212 },  StaticText { disabled, "Unsaved changes will be lost. Discard and start fresh?" };
    }
};

/* Open dialog — up to 9 saved notes as clickable buttons. */
resource 'DLOG' (129) {
    { 30, 35, 230, 300 },
    dBoxProc, visible, noGoAway, 0x0, 129,
    "", noAutoCenter
};

resource 'DITL' (129) {
    {
        { 175, 200, 195, 260 }, Button     { enabled, "Cancel" };
        { 6,    10,  22,  260 }, StaticText { disabled, "Click a note to open:" };
        { 28,   10,  44,  260 }, Button     { enabled, "" };
        { 44,   10,  60,  260 }, Button     { enabled, "" };
        { 60,   10,  76,  260 }, Button     { enabled, "" };
        { 76,   10,  92,  260 }, Button     { enabled, "" };
        { 92,   10,  108, 260 }, Button     { enabled, "" };
        { 108,  10,  124, 260 }, Button     { enabled, "" };
        { 124,  10,  140, 260 }, Button     { enabled, "" };
        { 140,  10,  156, 260 }, Button     { enabled, "" };
        { 156,  10,  172, 260 }, Button     { enabled, "" };
        { 178,  10,  194, 195 }, StaticText { disabled, "(or Cancel)" };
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

resource 'STR ' (128) {
    "Scratch"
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

type 'SCRT'
{
    byte;
};

resource 'SCRT' (0, sysHeap) {
    0
};

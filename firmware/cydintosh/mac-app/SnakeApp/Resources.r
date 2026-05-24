#include "Types.r"
#include "Icons.r"
#include "Menus.r"
#include "Processes.r"
#include "Finder.r"

resource 'ICN#' (128) {
    {
        $"0000000000000000"
        $"0000000000000000"
        $"0000003800000000"
        $"00000044C0000000"
        $"00000041C0000000"
        $"00000040C0000000"
        $"0007E04000000000"
        $"001C18470FE00000"
        $"003004780E1C0000"
        $"00200040080E0000"
        $"00400040080E0000"
        $"00400070000E0000"
        $"00400018000E0000"
        $"0040000F000C0000"
        $"00200001E0180000"
        $"0010000030700000"
        $"000C00000FC00000"
        $"0003E0000C000000"
        $"0000180018000000"
        $"00000FE060000000"
        $"0000000180000000"
        $"0000000200000000"
        $"0000000400000000"
        $"0000000800000000"
        $"0000000C00000000"
        $"0000000A00000000"
        $"0000000900000000"
        $"00000008C0000000"
        $"0000000840000000"
        $"0000000C20000000"
        $"0000000FC0000000"
        $"0000000000000000",
        $"0000003800000000"
        $"00000079C0000000"
        $"0000007BC0000000"
        $"0000007BC0000000"
        $"000FF07BE0000000"
        $"003FF87FFFF00000"
        $"007878FFFF1C0000"
        $"00781C7FFE3E0000"
        $"007000700E1E0000"
        $"006000780E1E0000"
        $"00600078001E0000"
        $"006000380E1E0000"
        $"006000380E1E0000"
        $"006000380E1E0000"
        $"00301E3FFE3E0000"
        $"003C7E3FFFFC0000"
        $"001FFC1FFFF80000"
        $"0007F8000FF00000"
        $"0000180018000000"
        $"00000FE060000000"
        $"0000000180000000"
        $"0000000300000000"
        $"00000007FE000000"
        $"00000003FE000000"
        $"0000000E07000000"
        $"0000000F0F800000"
        $"0000000F0FC00000"
        $"00000008FFE00000"
        $"00000008FFE00000"
        $"0000000FFFE00000"
        $"00000007FFE00000"
        $"0000000FFE000000"
    }
};

resource 'FREF' (128) {
    'APPL',
    0,
    ""
};

resource 'BNDL' (128) {
    'SNAK',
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
    128 * 1024,
    96  * 1024
};

resource 'STR ' (128) {
    "Snake"
};

type 'SNAK'
{
    byte;
};

resource 'SNAK' (0, sysHeap) {
    0
};

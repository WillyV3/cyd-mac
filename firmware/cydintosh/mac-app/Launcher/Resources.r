#include "Types.r"
#include "Icons.r"
#include "Processes.r"
#include "Finder.r"

resource 'ICN#' (128) {
    {
        $"0000000000000000"
        $"0007FFFFFFFFE000"
        $"0007800000007E00"
        $"00078000000007E0"
        $"000780FF80FF80E0"
        $"000780FF80FF80E0"
        $"000780000000FFE0"
        $"00078000000007E0"
        $"00078000000007E0"
        $"000780FF80FF80E0"
        $"000780FF80FF80E0"
        $"000780000000FFE0"
        $"00078000000007E0"
        $"00078000000007E0"
        $"000780FF80FF80E0"
        $"000780FF80FF80E0"
        $"000780000000FFE0"
        $"00078000000007E0"
        $"0007FFFFFFFFE000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000",
        $"0000000000000000"
        $"000FFFFFFFFFF000"
        $"000FFFFFFFFFFF00"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"000FFFFFFFFFFFF0"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
        $"0000000000000000"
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
    'LNCH',
    0,
    {
        'ICN#', { 0, 128 },
        'FREF', { 0, 128 }
    }
};

resource 'STR ' (128) {
    "Launcher"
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
    256 * 1024,
    128 * 1024
};

type 'LNCH'
{
    byte;
};

resource 'LNCH' (0, sysHeap) {
    0
};

#pragma once

// Generated at build time from the actual source tree (not configure time).
struct DarkeyeBuildIdentity {
    const char *commit;
    bool dirty;
    const char *patchSummary;
    const char *source;
};

const DarkeyeBuildIdentity &darkeyeBuildIdentity();

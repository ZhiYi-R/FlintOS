/**
 * @file Frontends/classic/RefApp.h
 * @brief Classic 256x127 / 131x64 standalone Engineering Reference App entrypoint.
 */
#pragma once

class UI_Display;

enum RefAppExit {
    REF_APP_HOME     = 0,
    REF_APP_HANDOFF  = 1,
    REF_APP_SHUTDOWN = 2,
};

int RunRefApp(UI_Display *disp);

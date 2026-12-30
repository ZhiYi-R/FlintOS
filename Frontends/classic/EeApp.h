/**
 * @file Frontends/classic/EeApp.h
 * @brief Classic 256x127 / 131x64 standalone EE App entrypoint.
 */
#pragma once

class UI_Display;

enum EeAppExit {
    EE_APP_HOME     = 0,
    EE_APP_HANDOFF  = 1,
    EE_APP_SHUTDOWN = 2,
};

int RunEeApp(UI_Display *disp);

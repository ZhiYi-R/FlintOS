/**
 * @file Frontends/classic/MatrixApp.h
 * @brief Classic 256x127 / 131x64 standalone Matrix App entrypoint.
 */
#pragma once

class UI_Display;

enum MatrixAppExit {
    MATRIX_APP_HOME     = 0,
    MATRIX_APP_HANDOFF  = 1,
    MATRIX_APP_SHUTDOWN = 2,
};

int RunMatrixApp(UI_Display *disp);

/**
 * @file Frontends/classic/SolverApp.h
 * @brief Classic 256x127 / 131x64 standalone Solver App entrypoint.
 */
#pragma once

class UI_Display;

enum SolverAppExit {
    SOLVER_APP_HOME     = 0,
    SOLVER_APP_HANDOFF  = 1,
    SOLVER_APP_SHUTDOWN = 2,
};

int RunSolverApp(UI_Display *disp);

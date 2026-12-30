/**
 * @file Frontends/classic/ProbApp.h
 * @brief Classic 256x127 / 131x64 standalone Probability & Statistics App entrypoint.
 */
#pragma once

class UI_Display;

enum ProbAppExit {
    PROB_APP_HOME     = 0,
    PROB_APP_HANDOFF  = 1,
    PROB_APP_SHUTDOWN = 2,
};

int RunProbApp(UI_Display *disp);

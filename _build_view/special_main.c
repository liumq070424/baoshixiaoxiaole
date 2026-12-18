#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string.h>
#include "GameView.h"
#include "gem/GameController.h"

int controller_test_load_board(GameController* c, const char* text);
void controller_test_set_state(GameController* c, int score, int movesLeft, int phase);

static const LevelConfig kLevels[3] = {
    { "L1", 800, 15, 20261216u },
    { "L2", 1500, 20, 20261217u },
    { "L3", 2500, 25, 20261218u }
};

static const char* kBoard =
    "01 02 03 04 10 20 30 40\n"
    "00 11 22 33 44 12 23 34\n"
    "10 20 30 40 00 10 20 30\n"
    "21 31 41 01 11 21 31 41\n"
    "02 12 22 32 42 03 13 23\n"
    "33 43 04 14 24 34 44 10\n"
    "00 10 20 30 40 01 02 03\n"
    "04 14 24 34 44 13 23 33\n";

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    GameController* c;
    GameView* v;
    int rc;
    (void)hi; (void)hp; (void)cmd; (void)show;
    c = controller_create(kLevels, 3);
    controller_test_load_board(c, kBoard);
    if (strstr(GetCommandLineA(), "clear")) {
        controller_test_set_state(c, 900, 5, (int)PHASE_LEVEL_CLEAR);
    } else if (strstr(GetCommandLineA(), "over")) {
        controller_test_set_state(c, 300, 0, (int)PHASE_GAME_OVER);
    }
    v = view_create(c);
    rc = view_run(v);
    view_destroy(v);
    controller_destroy(c);
    return rc;
}

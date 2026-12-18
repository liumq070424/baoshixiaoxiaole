/* src/core/GameController.c
 * 【本地临时桩实现】仅用于成员C在本地联调界面；
 * 正式实现由成员D交付，拿到成员D代码后请整体替换本文件。
 */
#include "gem/GameController.h"
#include "gem/MatchEngine.h"

#include <stdlib.h>
#include <string.h>

#define UNDO_MAX 64

typedef struct {
    BoardState board;
    int score;
    int movesLeft;
} UndoEntry;

struct GameController {
    LevelConfig* levels;
    int levelCount;
    int levelIdx;
    BoardModel board;
    int score;
    int movesLeft;
    Phase phase;
    Pos selected;
    TurnReport lastReport;
    UndoEntry undo[UNDO_MAX];
    int undoTop;
};

static void reset_selection(GameController* c)
{
    c->selected.r = -1;
    c->selected.c = -1;
}

GameController* controller_create(const LevelConfig* levels, int levelCount)
{
    GameController* c;
    int i;
    if (!levels || levelCount <= 0) return NULL;
    c = (GameController*)calloc(1, sizeof(GameController));
    if (!c) return NULL;
    c->levels = (LevelConfig*)calloc((size_t)levelCount, sizeof(LevelConfig));
    if (!c->levels) { free(c); return NULL; }
    for (i = 0; i < levelCount; i++) c->levels[i] = levels[i];
    c->levelCount = levelCount;
    controller_start_level(c, 0);
    return c;
}

void controller_destroy(GameController* c)
{
    if (!c) return;
    free(c->levels);
    free(c);
}

void controller_start_level(GameController* c, int idx)
{
    if (!c) return;
    if (idx < 0 || idx >= c->levelCount) return;
    c->levelIdx = idx;
    board_init(&c->board, c->levels[idx].seed);
    c->score = 0;
    c->movesLeft = c->levels[idx].moves;
    c->phase = PHASE_IDLE;
    reset_selection(c);
    c->undoTop = 0;
    c->lastReport.kind = TURN_NONE;
    c->lastReport.stepCount = 0;
    c->lastReport.gained = 0;
}

void controller_restart_level(GameController* c)
{
    if (!c) return;
    controller_start_level(c, c->levelIdx);
}

void controller_next_level(GameController* c)
{
    int next;
    if (!c) return;
    if (c->phase != PHASE_LEVEL_CLEAR) return;
    next = c->levelIdx + 1;
    if (next >= c->levelCount) return;   /* 没有下一关：不做任何事（A-D2） */
    controller_start_level(c, next);
}

void controller_select_cell(GameController* c, Pos p)
{
    if (!c) return;
    if (c->phase != PHASE_IDLE) return;
    if (!board_in_bounds(p.r, p.c)) return;
    if (c->selected.r < 0) {
        c->selected = p;
        return;
    }
    if (c->selected.r == p.r && c->selected.c == p.c) {
        reset_selection(c);
        return;
    }
    if (board_are_adjacent(c->selected, p)) {
        Pos a = c->selected;
        controller_try_swap(c, a, p);
        return;
    }
    c->selected = p;
}

int controller_try_swap(GameController* c, Pos a, Pos b)
{
    BoardModel tmp;
    MatchResult mr;
    CascadeResult cr;
    int i;

    if (!c) return 0;
    if (c->phase != PHASE_IDLE) return 0;
    if (!board_in_bounds(a.r, a.c) || !board_in_bounds(b.r, b.c)) return 0;
    if (!board_are_adjacent(a, b)) return 0;

    tmp = c->board;
    board_swap(&tmp, a, b);
    match_find(&tmp, &mr);
    reset_selection(c);

    if (mr.groupCount == 0) {
        c->lastReport.kind = TURN_INVALID_SWAP;
        c->lastReport.a = a;
        c->lastReport.b = b;
        c->lastReport.boardBefore = board_snapshot(&c->board);
        c->lastReport.stepCount = 0;
        c->lastReport.gained = 0;
        return 0;
    }

    /* 合法交换：先压撤销快照；栈满时丢弃最旧一条（A-D1） */
    if (c->undoTop >= UNDO_MAX) {
        memmove(&c->undo[0], &c->undo[1], sizeof(UndoEntry) * (size_t)(UNDO_MAX - 1));
        c->undoTop = UNDO_MAX - 1;
    }
    {
        UndoEntry* e = &c->undo[c->undoTop++];
        e->board = board_snapshot(&c->board);
        e->score = c->score;
        e->movesLeft = c->movesLeft;
    }

    c->lastReport.kind = TURN_DONE;
    c->lastReport.a = a;
    c->lastReport.b = b;
    c->lastReport.boardBefore = board_snapshot(&c->board);

    board_swap(&c->board, a, b);
    match_resolve_cascade(&c->board, &cr);

    c->score += cr.totalScore;
    if (c->movesLeft > 0) c->movesLeft--;
    c->phase = PHASE_ANIMATING;

    for (i = 0; i < cr.stepCount; i++) c->lastReport.steps[i] = cr.steps[i];
    c->lastReport.stepCount = cr.stepCount;
    c->lastReport.gained = cr.totalScore;
    return 1;
}

void controller_undo(GameController* c)
{
    UndoEntry* e;
    if (!c) return;
    if (c->phase != PHASE_IDLE) return;
    if (c->undoTop <= 0) return;
    e = &c->undo[--c->undoTop];
    board_restore(&c->board, e->board);
    c->score = e->score;
    c->movesLeft = e->movesLeft;
    reset_selection(c);
    c->lastReport.kind = TURN_NONE;
    c->lastReport.stepCount = 0;
    c->lastReport.gained = 0;
}

void controller_finish_animation(GameController* c)
{
    if (!c) return;
    c->lastReport.kind = TURN_NONE;
    if (c->phase == PHASE_ANIMATING) {
        if (c->score >= c->levels[c->levelIdx].targetScore) c->phase = PHASE_LEVEL_CLEAR;
        else if (c->movesLeft <= 0) c->phase = PHASE_GAME_OVER;
        else c->phase = PHASE_IDLE;
    }
}

int controller_hint(const GameController* c, Pos* a, Pos* b)
{
    if (!c) return 0;
    return match_find_hint(&c->board, a, b);
}

const BoardModel* controller_board(const GameController* c)
{
    return c ? &c->board : NULL;
}

HudState controller_hud(const GameController* c)
{
    HudState h;
    memset(&h, 0, sizeof(h));
    if (!c) return h;
    h.level = c->levelIdx + 1;
    h.score = c->score;
    h.target = c->levels[c->levelIdx].targetScore;
    h.movesLeft = c->movesLeft;
    h.phase = c->phase;
    h.selected = c->selected;
    return h;
}

const TurnReport* controller_last_report(const GameController* c)
{
    return c ? &c->lastReport : NULL;
}

/* ---- 仅本地视图测试用：直接注入盘面与状态 ---- */
int controller_test_load_board(GameController* c, const char* text)
{
    if (!c) return 0;
    return board_load_dump(&c->board, text);
}
void controller_test_set_state(GameController* c, int score, int movesLeft, int phase)
{
    if (!c) return;
    c->score = score;
    c->movesLeft = movesLeft;
    c->phase = (Phase)phase;
}

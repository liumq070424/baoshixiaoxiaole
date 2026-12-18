/* include/gem/GameController.h —— 成员D实现 */
#ifndef GEM_GAME_CONTROLLER_H
#define GEM_GAME_CONTROLLER_H

#include "gem/BoardModel.h"
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 不透明类型：内部字段由成员D在 GameController.c 里定义 */
typedef struct GameController GameController;

GameController* controller_create(const LevelConfig* levels, int levelCount);
void controller_destroy(GameController* c);

void controller_start_level(GameController* c, int idx);
void controller_restart_level(GameController* c);
void controller_next_level(GameController* c);   /* 仅在 PHASE_LEVEL_CLEAR 下有效 */

/* 点选、取消选择；与已选格相邻时尝试交换 */
void controller_select_cell(GameController* c, Pos p);

/* 相邻两格尝试交换。合法执行返回 1；非法回滚并返回 0 */
int controller_try_swap(GameController* c, Pos a, Pos b);

void controller_undo(GameController* c);

/* View 播完动画后调用；清空 lastReport 的 kind，并判定过关/失败 */
void controller_finish_animation(GameController* c);

int controller_hint(const GameController* c, Pos* a, Pos* b);

const BoardModel* controller_board(const GameController* c);
HudState controller_hud(const GameController* c);

/* 返回的指针一直有效到下一次调用 controller_ 的写操作（选格、交换、撤销等）为止 */
const TurnReport* controller_last_report(const GameController* c);

#ifdef __cplusplus
}
#endif
#endif

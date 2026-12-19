#ifndef GEM_GAME_CONTROLLER_H
#define GEM_GAME_CONTROLLER_H

#include "gem/BoardModel.h"
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

//游戏控制器：回合状态机、撤销栈、关卡与计分
typedef struct GameController GameController;									//不透明类型，内部字段在GameController.c里定义
GameController* controller_create(const LevelConfig* levels, int levelCount);	//创建控制器
void controller_destroy(GameController* c);										//销毁控制器
void controller_start_level(GameController* c, int idx);						//开始第idx关
void controller_restart_level(GameController* c);								//用同一seed重开本关
void controller_next_level(GameController* c);									//进入下一关，仅在PHASE_LEVEL_CLEAR下有效
void controller_select_cell(GameController* c, Pos p);							//点空格选中，点同一格取消，点相邻格尝试交换
int controller_try_swap(GameController* c, Pos a, Pos b);						//相邻两格尝试交换，合法返回1，非法回滚返回0
void controller_undo(GameController* c);										//撤销上一次合法交换
//View播完动画后调用：清空lastReport的kind，判定过关/失败
void controller_finish_animation(GameController* c);							//动画结束，结算本回合
int controller_hint(const GameController* c, Pos* a, Pos* b);					//找一组提示交换，找到返回1，否则返回0
const BoardModel* controller_board(const GameController* c);					//取只读棋盘
HudState controller_hud(const GameController* c);								//取HUD状态
//返回的指针一直有效到下一次controller_写操作为止
const TurnReport* controller_last_report(const GameController* c);				//取最近一次操作报告
int controller_stars(const GameController* c);									//拓展功能：结算星级（1/2/3），只读

#ifdef __cplusplus
}
#endif
#endif

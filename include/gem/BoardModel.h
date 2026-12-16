#ifndef GEM_BOARD_MODEL_H
#define GEM_BOARD_MODEL_H

#include <stdint.h>
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

//棋盘模型：盘面读写、交换、消除、下落补充与快照
void board_init(BoardModel* b, uint32_t seed);					//用种子生成新盘面，保证没有初始三连
int board_in_bounds(int r, int c);								//坐标是否在棋盘内
const Gem* board_at(const BoardModel* b, int r, int c);			//读单格，越界返回NULL
void board_set(BoardModel* b, Pos p, Gem g);					//改写单格，测试摆盘、生成特殊宝石时用
int board_are_adjacent(Pos a, Pos b);							//两格是否上下左右相邻（四邻接）
void board_swap(BoardModel* board, Pos a, Pos b);				//无条件交换两格，不判断相邻与合法性
void board_erase(BoardModel* b, Pos p);							//置空（GEM_EMPTY），后续交给下落补充
void board_apply_gravity_and_refill(BoardModel* b);				//每列从下往上压实，顶部空出的格子用b->rng补新宝石
BoardState board_snapshot(const BoardModel* b);					//复制整盘快照，值返回
void board_restore(BoardModel* b, BoardState s);				//把快照写回棋盘
void board_dump(const BoardModel* b, char* out, int outSize);	//导出文本盘面给测试/读档用，out至少1024字节
int board_load_dump(BoardModel* b, const char* text);			//从文本还原盘面，成功返回1，不合法返回0

#ifdef __cplusplus
}
#endif
#endif

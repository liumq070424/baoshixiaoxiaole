/* include/gem/BoardModel.h —— 成员B实现 */
#ifndef GEM_BOARD_MODEL_H
#define GEM_BOARD_MODEL_H

#include <stdint.h>
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 用种子生成新盘面，保证没有初始三连 */
void board_init(BoardModel* b, uint32_t seed);

int board_in_bounds(int r, int c);

/* 越界返回 NULL */
const Gem* board_at(const BoardModel* b, int r, int c);

/* 改写单格，测试摆盘、生成特殊宝石时使用 */
void board_set(BoardModel* b, Pos p, Gem g);
int board_are_adjacent(Pos a, Pos b);

/* 无条件交换两格，不判断合法性 */
void board_swap(BoardModel* b, Pos a, Pos p2);

/* 置空（GEM_EMPTY） */
void board_erase(BoardModel* b, Pos p);

/* 每列从下往上压实，顶部空出来的格子用 b->rng 补新宝石 */
void board_apply_gravity_and_refill(BoardModel* b);

BoardState board_snapshot(const BoardModel* b);
void board_restore(BoardModel* b, BoardState s);

/* 文本盘面，测试与读档用，格式自定但必须稳定；out 至少保证 1024 字节够用 */
void board_dump(const BoardModel* b, char* out, int outSize);

/* 从文本还原盘面；成功返回 1，文本不合法返回 0 */
int board_load_dump(BoardModel* b, const char* text);

#ifdef __cplusplus
}
#endif
#endif

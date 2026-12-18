/* include/gem/MatchEngine.h —— 组长实现 */
#ifndef GEM_MATCH_ENGINE_H
#define GEM_MATCH_ENGINE_H

#include "gem/BoardModel.h"
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 扫描全盘横向、纵向 ≥3 连，按共享格合并成组，并判定每组生成的特殊宝石。只读 */
void match_find(const BoardModel* b, MatchResult* out);

/* 完整级联：扫描 → 消除 → 特殊宝石扩散 → 生成 → 下落补充 → 再扫描，直到无匹配或 50 轮。
   会修改 b，每轮写入 out->steps，最后填 out->stepCount 和 out->totalScore */
void match_resolve_cascade(BoardModel* b, CascadeResult* out);

/* 找出一组可行的相邻交换；找到返回 1，没有返回 0。只读，不修改棋盘 */
int match_find_hint(const BoardModel* b, Pos* outA, Pos* outB);

#ifdef __cplusplus
}
#endif
#endif

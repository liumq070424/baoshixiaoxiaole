#ifndef GEM_MATCH_ENGINE_H
#define GEM_MATCH_ENGINE_H

#include "gem/BoardModel.h"
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

//匹配引擎：扫描成组、特殊宝石、级联消除与提示
void match_find(const BoardModel* b, MatchResult* out);									//扫全盘横竖≥3连，共享格合并成组，定特殊宝石；只读
//完整级联：扫描→消除→特殊宝石扩散→生成→下落补充→再扫描，直到无匹配或50轮；会修改b，每轮写进out->steps，最后填stepCount和totalScore
void match_resolve_cascade(BoardModel* b, CascadeResult* out);							//多轮消除，每轮结果写进CascadeStep
int match_find_hint(const BoardModel* b, Pos* outA, Pos* outB);							//找一组可行的相邻交换，找到返回1，否则返回0；只读

//拓展功能：双彩虹
//判断a、b两格是否均为SPECIAL_RAINBOW；是返回1，越界或不是返回0；只读，不修改棋盘与rng
int match_is_rainbow_pair(const BoardModel* b, Pos a, Pos b2);
//交换两颗相邻彩虹宝石并清空全屏64格，随后下落补充并继续普通级联；参数不满足时不修改棋盘，out->stepCount/totalScore置0
void match_resolve_rainbow_swap(BoardModel* b, Pos a, Pos b2, CascadeResult* out);

//拓展功能：特殊宝石组合（行/列/炸弹两两交换，不含彩虹）
//判断a、b2是否相邻且两格都是行/列/炸弹宝石；是返回1，越界或不满足返回0；只读，不修改棋盘与rng
int match_is_special_combo(const BoardModel* b, Pos a, Pos b2);
//交换两颗相邻的非彩虹特殊宝石并按组合类型清第1轮，随后下落补充并从第2轮起普通级联；不满足时不改棋盘，out->stepCount/totalScore置0
void match_resolve_special_combo(BoardModel* b, Pos a, Pos b2, CascadeResult* out);

#ifdef __cplusplus
}
#endif
#endif

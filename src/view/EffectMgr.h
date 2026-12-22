/* src/view/EffectMgr.h —— 轻量粒子/光束/冲击环特效管理器（上限 256 粒子） */
#ifndef GEM_EFFECT_MGR_H
#define GEM_EFFECT_MGR_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct EffectMgr EffectMgr;

EffectMgr* effect_create(void);
void      effect_destroy(EffectMgr* fx);

/* 清理过期实体；返回 1 表示仍有活动特效（需要继续刷新帧） */
int  effect_active(EffectMgr* fx);

/* 消除：同色碎片粒子 + 扩散冲击环 + 中心闪光 */
void effect_spawn_clear(EffectMgr* fx, float x, float y, int color, int combo);
/* 行/列特殊宝石：横向/纵向光束（horizontal=1 行，index 为行/列号） */
void effect_spawn_line(EffectMgr* fx, int horizontal, int index, int color);
/* 炸弹：圆形冲击波 + 轻微屏幕震动 */
void effect_spawn_bomb(EffectMgr* fx, float x, float y, int color);
/* 彩虹：全屏棱镜闪光 + 多色粒子雨 */
void effect_spawn_rainbow(EffectMgr* fx);
/* 结算：胜利彩纸 */
void effect_spawn_confetti(EffectMgr* fx, int win);

/* 屏幕震动偏移（像素） */
void effect_shake_offset(EffectMgr* fx, int* dx, int* dy);

/* 绘制：世界层（棋盘上方的光束/冲击环/粒子）与遮罩层（彩纸） */
void effect_draw_world(EffectMgr* fx, HDC dc,
                       float board_x, float board_y, float cell,
                       int cols, int rows);
void effect_draw_overlay(EffectMgr* fx, HDC dc);

#ifdef __cplusplus
}
#endif

#endif /* GEM_EFFECT_MGR_H */

/* src/view/GemRender.h —— 立体切面宝石与特殊标记叠加层（GDI+） */
#ifndef GEM_GEM_RENDER_H
#define GEM_GEM_RENDER_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 启动时预渲染 5 种基础宝石贴图到缓存位图 */
void gem_render_init(void);
void gem_render_shutdown(void);

/* 绘制一颗宝石：cx/cy 为格子中心，cell 为格边长（64），scale 为额外缩放，
   color 0..4，special 对应 Special 枚举（0=普通，1=行，2=列，3=炸弹，4=彩虹），
   alpha 为整体透明度，time_ms 用于彩虹/光晕动画。 */
void gem_draw(HDC dc, float cx, float cy, float cell, float scale,
              int color, int special, float alpha, double time_ms);

#ifdef __cplusplus
}
#endif

#endif /* GEM_GEM_RENDER_H */

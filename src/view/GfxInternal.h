/* src/view/GfxInternal.h —— 仅限 C++ 渲染模块（GfxUtils / GemRender / EffectMgr）内部共享 */
#ifndef GEM_GFX_INTERNAL_H
#define GEM_GFX_INTERNAL_H

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#ifndef GFX_PI
#define GFX_PI 3.14159265358979323846
#endif

/* 当前帧的 GDI+ 绘图上下文（由 gfx_begin_frame 创建，gfx_end_frame 释放） */
Gdiplus::Graphics* gfx_graphics(void);

/* 当前帧时间戳（毫秒） */
ULONGLONG gfx_now_ms(void);

/* 可复用的辅助：创建圆角矩形路径 */
void gfx_make_round_rect(Gdiplus::GraphicsPath* path,
                         float x, float y, float w, float h, float radius);

/* 5 种宝石的主题配色（供 GemRender 与 EffectMgr 共用） */
struct GemPalette {
    Gdiplus::Color fillTop;
    Gdiplus::Color fillBottom;
    Gdiplus::Color highlight;
    Gdiplus::Color outline;
    Gdiplus::Color facetLight;
    Gdiplus::Color facetDark;
};

const GemPalette* gfx_gem_palette(int colorIndex);

/* GDI 风格 COLORREF 转 GDI+ Color（带透明度） */
inline Gdiplus::Color gfx_color(COLORREF c, int a = 255)
{
    return Gdiplus::Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c));
}
inline Gdiplus::Color gfx_rgba(int r, int g, int b, int a = 255)
{
    return Gdiplus::Color((BYTE)a, (BYTE)r, (BYTE)g, (BYTE)b);
}

#endif

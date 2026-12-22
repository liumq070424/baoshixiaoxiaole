/* src/view/GfxUtils.h —— 全局视觉主题与 GDI+ 绘制工具（C 可调用接口）
 *
 * 全部绘制函数都作用于 gfx_begin_frame() 建立的当前帧 Graphics；
 * GameView 仍保留双缓冲 HDC，最后用 BitBlt 呈现。
 * 不依赖任何外部图片资源：背景、棋盘、宝石贴图均在启动时程序化预渲染缓存。
 */
#ifndef GEM_GFX_UTILS_H
#define GEM_GFX_UTILS_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 字体角色：与原 GameView 的 HFONT 一一对应 */
typedef enum {
    GFX_FONT_TITLE = 0,
    GFX_FONT_NORMAL,
    GFX_FONT_SMALL,
    GFX_FONT_BUTTON,
    GFX_FONT_BIG,
    GFX_FONT_HUGE,
    GFX_FONT_COUNT
} GfxFontRole;

/* 面板/按钮强调色 */
typedef enum {
    GFX_ACCENT_NEUTRAL = 0,
    GFX_ACCENT_BLUE,
    GFX_ACCENT_GREEN,
    GFX_ACCENT_RED,
    GFX_ACCENT_GOLD,
    GFX_ACCENT_PURPLE
} GfxAccent;

typedef enum {
    GFX_BTN_NORMAL = 0,
    GFX_BTN_GREEN
} GfxButtonStyle;

int  gfx_init(void);
void gfx_shutdown(void);

/* 帧生命周期：所有 gfx_* / gem_draw / effect_draw 必须在其间调用 */
void gfx_begin_frame(HDC dc, ULONGLONG now_ms);
void gfx_end_frame(void);
ULONGLONG gfx_now_ms(void);

/* 世界坐标平移（用于屏幕震动） */
void gfx_push_translate(float dx, float dy);
void gfx_pop_translate(void);

/* 画面 */
void gfx_background(HDC dc);
void gfx_overlay_rect(HDC dc, int x1, int y1, int x2, int y2,
                      int r, int g, int b, int a);
void gfx_radial_focus(HDC dc, float cx, float cy, float radius, float alpha);
void gfx_vignette(HDC dc, int r, int g, int b, int alpha);

/* 卡片 / 按钮 / 文本 */
void gfx_glass_card(HDC dc, int x1, int y1, int x2, int y2, int radius,
                    GfxAccent accent, int shadow, int glow, float alpha);
void gfx_button(HDC dc, const RECT* rc, const wchar_t* label,
                int enabled, int hover, int pressed, GfxButtonStyle style);
void gfx_capsule(HDC dc, int x1, int y1, int x2, int y2,
                 COLORREF fill, COLORREF border, float alpha);

void gfx_register_fonts(HFONT title, HFONT normalFont, HFONT smallFont,
                        HFONT button, HFONT big, HFONT huge);
void gfx_text_hfont(HDC dc, HFONT font, COLORREF color, const wchar_t* text,
                    int x, int y, int w, int h, UINT flags);
void gfx_text_gold(HDC dc, GfxFontRole role, const wchar_t* text,
                   int x, int y, int w, int h, UINT flags);
void gfx_text_fly(HDC dc, int pixel_size, const wchar_t* text,
                  float cx, float cy, float scale, float alpha);

/* 进度条 / 棋盘 / 格子高亮 */
void gfx_progress_bar(HDC dc, int x, int y, int w, int h,
                      float ratio, float pulse,
                      const float* marks, int markCount);
void gfx_board_slot(HDC dc, int board_x, int board_y, int cell,
                    int cols, int rows, float alpha);
void gfx_cell_frame(HDC dc, int x1, int y1, int x2, int y2,
                    COLORREF color, int width, float alpha);
void gfx_selected_glow(HDC dc, int x1, int y1, int x2, int y2,
                       float pulse, float alpha);
void gfx_hint_frame(HDC dc, int x1, int y1, int x2, int y2,
                    float pulse, float alpha);

/* 选关任务弹窗专用装饰绘制 */
void gfx_popup_panel(HDC dc, int x1, int y1, int x2, int y2, int radius);
void gfx_popup_texture(HDC dc, int x1, int y1, int x2, int y2, int radius);
void gfx_popup_title_glow(HDC dc, float cx, float cy, float rx, float ry, float alpha);
void gfx_popup_title_badge(HDC dc, int x1, int y1, int x2, int y2, int radius);
void gfx_popup_card(HDC dc, int x1, int y1, int x2, int y2, int radius);
void gfx_popup_icon_badge(HDC dc, float cx, float cy, float radius,
                          COLORREF accent, float alpha);
void gfx_popup_hourglass(HDC dc, float cx, float cy, float size,
                         COLORREF color, float alpha);
void gfx_popup_rail(HDC dc, float x1, float x2, float y, float alpha);
void gfx_popup_milestone_glow(HDC dc, float cx, float cy, float radius, float alpha);
void gfx_popup_start_fx(HDC dc, const RECT* rc, const wchar_t* label,
                        int hover, int pressed, ULONGLONG now_ms);

/* 结算星星 / 光芒 / 漂浮装饰宝石 */
void gfx_draw_star(HDC dc, float cx, float cy, float r,
                   int filled, float rotation, float alpha, float glow);
void gfx_draw_rays(HDC dc, float cx, float cy, float r,
                   float alpha, float rotation);
void gfx_draw_gem_deco(HDC dc, float cx, float cy, float cell_size,
                       int color, float alpha, float rot_deg);

#ifdef __cplusplus
}
#endif

#endif /* GEM_GFX_UTILS_H */

/* src/view/GfxUtils.cpp —— GDI+ 视觉主题实现：深空背景、玻璃卡片、立体按钮、文本、进度条、棋盘槽位
 * 所有静态资源（背景、棋盘）在首次使用时预渲染成 32 位 ARGB 位图并缓存，不在每帧重建。
 */
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include "GfxUtils.h"
#include "GfxInternal.h"

#include <math.h>
#include <stdio.h>
#include <wchar.h>
#include <vector>
#include <map>

using namespace Gdiplus;

/* ---------------- 全局渲染状态 ---------------- */

static ULONG_PTR g_token = 0;
static Graphics* g_gfx = NULL;
static HDC g_hdc = NULL;
static ULONGLONG g_now = 0;
static int g_started = 0;

static FontFamily* g_family = NULL;
static Font* g_fonts[GFX_FONT_COUNT] = { NULL };
static HFONT g_hfonts[GFX_FONT_COUNT] = { NULL };
static std::map<int, Font*>* g_sizeFonts = NULL;     /* 按像素尺寸缓存的字体（飘字用） */

static Bitmap* g_bg = NULL;
static Bitmap* g_board = NULL;
static int g_boardX = 0, g_boardY = 0, g_boardCell = 0, g_boardCols = 0, g_boardRows = 0;

/* 5 种宝石配色（与题目给定色值一致） */
static const GemPalette kPalettes[5] = {
    { /* 红 #FF4D6D -> #A80F3A, 高光 #FFD6E0 */
        Color(255, 255, 77, 109), Color(255, 168, 15, 58), Color(255, 255, 214, 224),
        Color(220, 74, 8, 32), Color(255, 255, 170, 180), Color(140, 92, 0, 28)
    },
    { /* 绿 #2EE59D -> #0B7F52, 高光 #C9FFE9 */
        Color(255, 46, 229, 157), Color(255, 11, 127, 82), Color(255, 201, 255, 233),
        Color(220, 4, 58, 38), Color(255, 170, 255, 222), Color(140, 0, 70, 44)
    },
    { /* 黄 #FFD166 -> #C86A00, 高光 #FFF5CC */
        Color(255, 255, 209, 102), Color(255, 200, 106, 0), Color(255, 255, 245, 204),
        Color(220, 122, 46, 0), Color(255, 255, 246, 200), Color(140, 110, 40, 0)
    },
    { /* 紫 #B388FF -> #5A2DB3, 高光 #EEDFFF */
        Color(255, 179, 136, 255), Color(255, 90, 45, 179), Color(255, 238, 223, 255),
        Color(220, 44, 16, 96), Color(255, 226, 204, 255), Color(140, 48, 18, 104)
    },
    { /* 蓝 #4CC9F0 -> #165BC2, 高光 #D6F5FF */
        Color(255, 76, 201, 240), Color(255, 22, 91, 194), Color(255, 214, 245, 255),
        Color(220, 8, 38, 100), Color(255, 190, 236, 255), Color(140, 8, 36, 96)
    }
};

const GemPalette* gfx_gem_palette(int colorIndex)
{
    if (colorIndex < 0 || colorIndex >= 5) colorIndex = 0;
    return &kPalettes[colorIndex];
}

/* ---------------- 小工具 ---------------- */

void gfx_make_round_rect(GraphicsPath* path, float x, float y, float w, float h, float radius)
{
    float d;
    if (!path) return;
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    if (radius > w * 0.5f) radius = w * 0.5f;
    if (radius > h * 0.5f) radius = h * 0.5f;
    if (radius <= 0.0f) {
        path->AddRectangle(RectF(x, y, w, h));
        return;
    }
    d = radius * 2.0f;
    path->AddArc(x, y, d, d, 180.0f, 90.0f);
    path->AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path->AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path->AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path->CloseFigure();
}

static void make_round_rect_path(GraphicsPath& p, float x, float y, float w, float h, float r)
{
    p.Reset();
    gfx_make_round_rect(&p, x, y, w, h, r);
}

static Color accentLight(GfxAccent accent)
{
    switch (accent) {
    case GFX_ACCENT_BLUE:   return gfx_rgba(140, 190, 255);
    case GFX_ACCENT_GREEN:  return gfx_rgba(130, 240, 180);
    case GFX_ACCENT_RED:    return gfx_rgba(255, 140, 140);
    case GFX_ACCENT_GOLD:   return gfx_rgba(255, 224, 150);
    case GFX_ACCENT_PURPLE: return gfx_rgba(200, 160, 255);
    default:                return gfx_rgba(126, 148, 200);
    }
}

static Color accentColor(GfxAccent accent)
{
    switch (accent) {
    case GFX_ACCENT_BLUE:   return gfx_rgba(110, 170, 255);
    case GFX_ACCENT_GREEN:  return gfx_rgba(66, 200, 130);
    case GFX_ACCENT_RED:    return gfx_rgba(235, 96, 96);
    case GFX_ACCENT_GOLD:   return gfx_rgba(255, 200, 90);
    case GFX_ACCENT_PURPLE: return gfx_rgba(160, 110, 250);
    default:                return gfx_rgba(70, 84, 124);
    }
}

static Color withAlpha(Color c, int a)
{
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    return Color((BYTE)a, c.GetR(), c.GetG(), c.GetB());
}

static Color scaleAlpha(Color c, float a)
{
    return withAlpha(c, (int)(c.GetA() * a + 0.5f));
}

/* ---------------- 初始化 / 关闭 ---------------- */

static void build_background(void)
{
    const int W = 800, H = 650;
    g_bg = new Bitmap(W, H, PixelFormat32bppPARGB);
    Graphics g(g_bg);
    g.SetSmoothingMode(SmoothingModeAntiAlias);

    /* 垂直渐变：深夜蓝 -> 宝蓝 -> 靛蓝 */
    {
        Color cols[4] = {
            gfx_rgba(8, 13, 34),
            gfx_rgba(13, 22, 54),
            gfx_rgba(20, 26, 72),
            gfx_rgba(28, 20, 66)
        };
        REAL pos[4] = { 0.0f, 0.42f, 0.78f, 1.0f };
        LinearGradientBrush lg(Point(0, 0), Point(0, H), cols[0], cols[3]);
        lg.SetInterpolationColors(cols, pos, 4);
        g.FillRectangle(&lg, 0, 0, W, H);
    }

    /* 大半径星云光斑（径向渐变） */
    {
        struct Blob { float cx, cy, rx, ry; int r, gg, b, a; };
        static const Blob blobs[3] = {
            { 170.0f, 120.0f, 330.0f, 260.0f,  54, 110, 255, 78 },
            { 660.0f, 520.0f, 360.0f, 280.0f, 128,  78, 235, 66 },
            { 420.0f, 300.0f, 420.0f, 320.0f,  30,  70, 170, 36 }
        };
        int bi;
        for (bi = 0; bi < 3; bi++) {
            GraphicsPath ep;
            ep.AddEllipse(blobs[bi].cx - blobs[bi].rx, blobs[bi].cy - blobs[bi].ry,
                          blobs[bi].rx * 2.0f, blobs[bi].ry * 2.0f);
            PathGradientBrush pgb(&ep);
            pgb.SetCenterPoint(PointF(blobs[bi].cx, blobs[bi].cy));
            pgb.SetCenterColor(gfx_rgba(blobs[bi].r, blobs[bi].gg, blobs[bi].b, blobs[bi].a));
            int cnt = ep.GetPointCount();
            std::vector<Color> surround((size_t)cnt,
                gfx_rgba(blobs[bi].r, blobs[bi].gg, blobs[bi].b, 0));
            pgb.SetSurroundColors(&surround[0], &cnt);
            g.FillPath(&pgb, &ep);
        }
    }

    /* 极淡斜向微光纹理 */
    {
        const int sx = 10;
        int i;
        for (i = 0; i < 3; i++) {
            float x0 = 120.0f + i * 260.0f;
            PointF pts[4] = {
                PointF(x0, -20.0f), PointF(x0 + 70.0f, -20.0f),
                PointF(x0 + 70.0f - 420.0f, H + 20.0f), PointF(x0 - 420.0f, H + 20.0f)
            };
            LinearGradientBrush lg(PointF(x0, 0), PointF(x0 - 300.0f, H),
                                   gfx_rgba(150, 200, 255, 0), gfx_rgba(150, 200, 255, 0));
            Color cols[3] = {
                gfx_rgba(150, 200, 255, 0), gfx_rgba(150, 200, 255, 16 + i * 4),
                gfx_rgba(150, 200, 255, 0)
            };
            REAL pos[3] = { 0.0f, 0.5f, 1.0f };
            lg.SetInterpolationColors(cols, pos, 3);
            g.FillPolygon(&lg, pts, 4);
        }
        (void)sx;
    }

    /* 星点 */
    {
        unsigned int seed = 20261222u;
        int i;
        for (i = 0; i < 190; i++) {
            float fx, fy, sz;
            int a;
            seed = seed * 1103515245u + 12345u;
            fx = (float)((seed >> 8) % (unsigned)(W * 10)) / 10.0f;
            seed = seed * 1103515245u + 12345u;
            fy = (float)((seed >> 8) % (unsigned)(H * 10)) / 10.0f;
            seed = seed * 1103515245u + 12345u;
            sz = 0.5f + (float)((seed >> 8) % 12) / 10.0f;
            seed = seed * 1103515245u + 12345u;
            a = 32 + (int)((seed >> 8) % 96);
            SolidBrush br(gfx_rgba(210, 226, 255, a));
            g.FillEllipse(&br, fx - sz * 0.5f, fy - sz * 0.5f, sz, sz);
            if (i % 17 == 0) {
                SolidBrush glow(gfx_rgba(180, 220, 255, 26));
                g.FillEllipse(&glow, fx - 2.5f, fy - 2.5f, 5.0f, 5.0f);
            }
        }
    }

    /* 四角暗角 */
    {
        LinearGradientBrush top(Point(0, 0), Point(0, 130), gfx_rgba(2, 4, 12, 150), gfx_rgba(2, 4, 12, 0));
        g.FillRectangle(&top, 0, 0, W, 130);
        LinearGradientBrush bot(Point(0, H - 150), Point(0, H), gfx_rgba(2, 4, 12, 0), gfx_rgba(2, 4, 12, 165));
        g.FillRectangle(&bot, 0, H - 150, W, 150);
        LinearGradientBrush left(Point(0, 0), Point(120, 0), gfx_rgba(2, 4, 12, 130), gfx_rgba(2, 4, 12, 0));
        g.FillRectangle(&left, 0, 0, 120, H);
        LinearGradientBrush right(Point(W - 120, 0), Point(W, 0), gfx_rgba(2, 4, 12, 0), gfx_rgba(2, 4, 12, 130));
        g.FillRectangle(&right, W - 120, 0, 120, H);
    }
}

static void build_fonts(void)
{
    static const float kSizes[GFX_FONT_COUNT] = { 21.5f, 16.5f, 13.5f, 18.0f, 38.0f, 41.0f };
    static const int kBold[GFX_FONT_COUNT] = { 1, 0, 0, 1, 1, 1 };
    int i;
    g_family = new FontFamily(L"Microsoft YaHei");
    if (g_family->GetLastStatus() != Ok) {
        delete g_family;
        g_family = new FontFamily(L"Arial");
    }
    for (i = 0; i < GFX_FONT_COUNT; i++) {
        g_fonts[i] = new Font(g_family, kSizes[i],
                              kBold[i] ? FontStyleBold : FontStyleRegular,
                              UnitPixel);
    }
    g_sizeFonts = new std::map<int, Font*>();
}

int gfx_init(void)
{
    GdiplusStartupInput input;
    if (g_started) return 1;
    if (GdiplusStartup(&g_token, &input, NULL) != Ok) return 0;
    g_started = 1;
    build_fonts();
    build_background();
    return 1;
}

void gfx_shutdown(void)
{
    if (!g_started) return;
    if (g_bg) { delete g_bg; g_bg = NULL; }
    if (g_board) { delete g_board; g_board = NULL; }
    if (g_sizeFonts) {
        std::map<int, Font*>::iterator it;
        for (it = g_sizeFonts->begin(); it != g_sizeFonts->end(); ++it) delete it->second;
        delete g_sizeFonts;
        g_sizeFonts = NULL;
    }
    if (g_family) { delete g_family; g_family = NULL; }
    {
        int i;
        for (i = 0; i < GFX_FONT_COUNT; i++) {
            if (g_fonts[i]) { delete g_fonts[i]; g_fonts[i] = NULL; }
        }
    }
    GdiplusShutdown(g_token);
    g_token = 0;
    g_started = 0;
}

/* ---------------- 帧控制 ---------------- */

void gfx_begin_frame(HDC dc, ULONGLONG now_ms)
{
    if (g_gfx) { delete g_gfx; g_gfx = NULL; }
    g_hdc = dc;
    g_now = now_ms;
    g_gfx = new Graphics(dc);
    g_gfx->SetSmoothingMode(SmoothingModeAntiAlias);
    g_gfx->SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g_gfx->SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g_gfx->SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
}

void gfx_end_frame(void)
{
    if (g_gfx) {
        g_gfx->Flush(FlushIntentionSync);
        delete g_gfx;
        g_gfx = NULL;
    }
    g_hdc = NULL;
}

Graphics* gfx_graphics(void)
{
    return g_gfx;
}

ULONGLONG gfx_now_ms(void)
{
    return g_now;
}

void gfx_push_translate(float dx, float dy)
{
    if (g_gfx) g_gfx->TranslateTransform(dx, dy, MatrixOrderAppend);
}

void gfx_pop_translate(void)
{
    if (g_gfx) g_gfx->ResetTransform();
}

/* ---------------- 背景与遮罩 ---------------- */

void gfx_background(HDC dc)
{
    (void)dc;
    if (!g_gfx || !g_bg) return;
    g_gfx->DrawImage(g_bg, 0, 0, 800, 650);
}

void gfx_overlay_rect(HDC dc, int x1, int y1, int x2, int y2, int r, int g, int b, int a)
{
    (void)dc;
    if (!g_gfx || a <= 0) return;
    SolidBrush br(gfx_rgba(r, g, b, a > 255 ? 255 : a));
    g_gfx->FillRectangle(&br, x1, y1, x2 - x1, y2 - y1);
}

void gfx_radial_focus(HDC dc, float cx, float cy, float radius, float alpha)
{
    (void)dc;
    GraphicsPath ep;
    int cnt, a;
    std::vector<Color> surround;
    if (!g_gfx || alpha <= 0.0f) return;
    g_gfx->SetSmoothingMode(SmoothingModeAntiAlias);
    ep.AddEllipse(cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    PathGradientBrush pgb(&ep);
    pgb.SetCenterPoint(PointF(cx, cy));
    a = (int)(alpha * 255.0f);
    if (a > 255) a = 255;
    /* 中心透明、四周压暗：形成径向聚焦 */
    pgb.SetCenterColor(gfx_rgba(2, 4, 12, 0));
    cnt = ep.GetPointCount();
    surround.assign((size_t)cnt, gfx_rgba(2, 4, 12, a));
    pgb.SetSurroundColors(&surround[0], &cnt);
    g_gfx->FillPath(&pgb, &ep);
}

void gfx_vignette(HDC dc, int r, int g, int b, int alpha)
{
    (void)dc;
    if (!g_gfx || alpha <= 0) return;
    {
        LinearGradientBrush top(Point(0, 0), Point(0, 150), gfx_rgba(r, g, b, alpha), gfx_rgba(r, g, b, 0));
        g_gfx->FillRectangle(&top, 0, 0, 800, 150);
        LinearGradientBrush bot(Point(0, 500), Point(0, 650), gfx_rgba(r, g, b, 0), gfx_rgba(r, g, b, alpha));
        g_gfx->FillRectangle(&bot, 0, 500, 800, 150);
        LinearGradientBrush left(Point(0, 0), Point(140, 0), gfx_rgba(r, g, b, alpha), gfx_rgba(r, g, b, 0));
        g_gfx->FillRectangle(&left, 0, 0, 140, 650);
        LinearGradientBrush right(Point(660, 0), Point(800, 0), gfx_rgba(r, g, b, 0), gfx_rgba(r, g, b, alpha));
        g_gfx->FillRectangle(&right, 660, 0, 140, 650);
    }
}

/* ---------------- 玻璃卡片 ---------------- */

void gfx_glass_card(HDC dc, int x1, int y1, int x2, int y2, int radius,
                    GfxAccent accent, int shadow, int glow, float alpha)
{
    float w = (float)(x2 - x1), h = (float)(y2 - y1);
    float r = (float)radius;
    GraphicsPath path;
    Color light, accentC;
    (void)dc;
    if (!g_gfx) return;
    if (alpha <= 0.001f) alpha = 1.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    make_round_rect_path(path, (float)x1, (float)y1, w, h, r);
    light = accentLight(accent);
    accentC = accentColor(accent);

    /* 底部柔和投影 */
    if (shadow) {
        int i;
        for (i = 0; i < 4; i++) {
            GraphicsPath sp;
            float grow = 1.5f + i * 2.2f;
            float off = 4.0f + i * 2.2f;
            SolidBrush sb(gfx_rgba(2, 4, 12, (int)((30 - i * 6) * alpha)));
            gfx_make_round_rect(&sp, x1 - grow, y1 + off, w + grow * 2.0f, h + grow, r + 4.0f);
            g_gfx->FillPath(&sb, &sp);
        }
    }

    /* 外发光 */
    if (glow) {
        int i;
        float pulse = 0.70f + 0.30f * (float)sin((double)g_now * 0.008);
        for (i = 1; i <= 3; i++) {
            GraphicsPath gp;
            Pen pen(withAlpha(accentC, (int)((44 - i * 10) * alpha * pulse)), 2.0f + i * 1.2f);
            gfx_make_round_rect(&gp, x1 - i * 1.6f, y1 - i * 1.6f,
                                w + i * 3.2f, h + i * 3.2f, r + i * 1.6f);
            g_gfx->DrawPath(&pen, &gp);
        }
    }

    /* 玻璃主体：上亮下暗三段渐变 */
    {
        Color cols[3] = {
            withAlpha(gfx_rgba(66, 84, 134), (int)(238 * alpha)),
            withAlpha(gfx_rgba(34, 44, 82), (int)(238 * alpha)),
            withAlpha(gfx_rgba(18, 24, 50), (int)(244 * alpha))
        };
        REAL pos[3] = { 0.0f, 0.45f, 1.0f };
        LinearGradientBrush lg(PointF((float)x1, (float)y1),
                               PointF((float)x1, (float)(y1 + h)), cols[0], cols[2]);
        lg.SetInterpolationColors(cols, pos, 3);
        g_gfx->FillPath(&lg, &path);
    }

    /* 顶部玻璃高光带 + 顶部内高光 */
    {
        GraphicsState st = g_gfx->Save();
        g_gfx->SetClip(&path);
        Color glCols[3] = {
            withAlpha(gfx_rgba(200, 224, 255), (int)(34 * alpha)),
            withAlpha(gfx_rgba(200, 224, 255), 0),
            withAlpha(gfx_rgba(200, 224, 255), 0)
        };
        REAL glPos[3] = { 0.0f, 0.45f, 1.0f };
        LinearGradientBrush gloss(PointF((float)x1, (float)y1),
                                  PointF((float)x1, (float)(y1 + h)),
                                  glCols[0], glCols[2]);
        gloss.SetInterpolationColors(glCols, glPos, 3);
        g_gfx->FillPath(&gloss, &path);
        g_gfx->Restore(st);
    }
    {
        GraphicsPath inner;
        LinearGradientBrush edge(PointF((float)x1, (float)y1),
                                 PointF((float)x1, (float)(y1 + h)),
                                 withAlpha(gfx_rgba(255, 255, 255), (int)(86 * alpha)),
                                 withAlpha(gfx_rgba(255, 255, 255), 0));
        Pen pen(&edge, 1.6f);
        gfx_make_round_rect(&inner, x1 + 1.0f, y1 + 1.0f, w - 2.0f, h - 2.0f, r - 1.0f);
        g_gfx->DrawPath(&pen, &inner);
    }

    /* 细描边渐变（上亮下暗，带强调色） */
    {
        LinearGradientBrush border(PointF((float)x1, (float)y1),
                                   PointF((float)x1, (float)(y1 + h)),
                                   withAlpha(light, (int)(190 * alpha)),
                                   withAlpha(gfx_rgba(40, 52, 88), (int)(220 * alpha)));
        Pen pen(&border, 1.8f);
        g_gfx->DrawPath(&pen, &path);
    }
}

/* ---------------- 胶囊标签 ---------------- */

void gfx_capsule(HDC dc, int x1, int y1, int x2, int y2,
                 COLORREF fill, COLORREF border, float alpha)
{
    GraphicsPath p;
    float h = (float)(y2 - y1);
    (void)dc;
    if (!g_gfx) return;
    gfx_make_round_rect(&p, (float)x1, (float)y1, (float)(x2 - x1), h, h * 0.5f);
    {
        SolidBrush fb(withAlpha(gfx_color(fill), (int)(210 * alpha)));
        g_gfx->FillPath(&fb, &p);
    }
    {
        LinearGradientBrush gloss(PointF((float)x1, (float)y1),
                                  PointF((float)x1, (float)y2),
                                  gfx_rgba(255, 255, 255, (int)(38 * alpha)),
                                  gfx_rgba(255, 255, 255, 0));
        g_gfx->FillPath(&gloss, &p);
    }
    {
        Pen pen(withAlpha(gfx_color(border), (int)(190 * alpha)), 1.2f);
        g_gfx->DrawPath(&pen, &p);
    }
}

/* ---------------- 文字（常规文字沿用原 GDI DrawTextW 渲染，保持清晰度） ---------------- */

static void gdi_draw_text_rect(const wchar_t* text, HFONT font, COLORREF color,
                               int x, int y, int w, int h, UINT flags)
{
    RECT rc;
    HGDIOBJ oldFont;
    if (!g_hdc || !font || !text || !text[0]) return;
    if (g_gfx) g_gfx->Flush(FlushIntentionSync);
    oldFont = SelectObject(g_hdc, font);
    SetBkMode(g_hdc, TRANSPARENT);
    SetTextColor(g_hdc, color);
    rc.left = x;
    rc.top = y;
    rc.right = x + w;
    rc.bottom = y + h;
    DrawTextW(g_hdc, text, -1, &rc, flags);
    SelectObject(g_hdc, oldFont);
    if (g_gfx) g_gfx->Flush(FlushIntentionSync);
}

/* ---------------- 立体水晶按钮 ---------------- */

static void draw_label_centered(const wchar_t* text, float cx, float cy,
                                Font* font, Color color, float shadowAlpha, float dy)
{
    if (!text || !g_gfx || !font) return;
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF rect(cx - 200.0f, cy - 30.0f + dy, 400.0f, 60.0f);
    if (shadowAlpha > 0.01f) {
        SolidBrush sh(gfx_rgba(4, 8, 20, (int)(180 * shadowAlpha)));
        g_gfx->DrawString(text, -1, font, rect, &sf, &sh);
    }
    SolidBrush br(color);
    g_gfx->DrawString(text, -1, font, rect, &sf, &br);
}

void gfx_button(HDC dc, const RECT* rc, const wchar_t* label,
                int enabled, int hover, int pressed, GfxButtonStyle style)
{
    float x, y, w, h, r = 12.0f;
    float dy;
    bool green = (style == GFX_BTN_GREEN);
    Color topC, midC, botC, borderTop, borderBot, textC, glowC;
    GraphicsPath path;
    (void)dc;
    if (!g_gfx || !rc) return;
    w = (float)(rc->right - rc->left);
    h = (float)(rc->bottom - rc->top);
    dy = 0.0f;
    if (enabled) {
        if (pressed) dy = 2.0f;
        else if (hover) dy = -1.0f;
    }
    x = (float)rc->left;
    y = (float)rc->top + dy;

    if (!enabled) {
        topC = gfx_rgba(54, 60, 84);
        midC = gfx_rgba(42, 47, 68);
        botC = gfx_rgba(30, 34, 52);
        borderTop = gfx_rgba(96, 106, 138);
        borderBot = gfx_rgba(54, 60, 84);
        textC = gfx_rgba(118, 126, 150);
        glowC = gfx_rgba(70, 84, 124);
    } else if (green) {
        topC = gfx_rgba(126, 240, 168);
        midC = gfx_rgba(48, 190, 122);
        botC = gfx_rgba(18, 122, 76);
        borderTop = gfx_rgba(196, 255, 220);
        borderBot = gfx_rgba(10, 82, 52);
        textC = gfx_rgba(255, 255, 255);
        glowC = gfx_rgba(110, 255, 175);
    } else {
        topC = gfx_rgba(112, 152, 226);
        midC = gfx_rgba(64, 98, 162);
        botC = gfx_rgba(34, 54, 106);
        borderTop = gfx_rgba(178, 210, 255);
        borderBot = gfx_rgba(24, 36, 78);
        textC = gfx_rgba(244, 248, 255);
        glowC = gfx_rgba(120, 180, 255);
    }

    make_round_rect_path(path, x, y, w, h, r);

    /* 底部投影 */
    {
        int i;
        for (i = 0; i < 3; i++) {
            GraphicsPath sp;
            SolidBrush sb(gfx_rgba(3, 6, 16, enabled ? (60 - i * 14) : 36));
            float grow = 0.5f + i * 1.4f;
            float off = enabled ? (4.0f + i * 2.0f - (pressed ? 2.0f : 0.0f)) : 2.0f;
            gfx_make_round_rect(&sp, x - grow, (float)rc->top + off, w + grow * 2.0f, h, r + 2.0f);
            g_gfx->FillPath(&sb, &sp);
        }
    }

    /* hover 外发光 */
    if (enabled && hover) {
        int i;
        for (i = 1; i <= 3; i++) {
            GraphicsPath gp;
            Pen pen(withAlpha(glowC, 48 - i * 11), 2.0f + i);
            gfx_make_round_rect(&gp, x - i * 1.5f, y - i * 1.5f,
                                w + i * 3.0f, h + i * 3.0f, r + i * 1.5f);
            g_gfx->DrawPath(&pen, &gp);
        }
    }

    /* 主体渐变 */
    {
        Color cols[3] = { topC, midC, botC };
        REAL pos[3] = { 0.0f, 0.48f, 1.0f };
        LinearGradientBrush lg(PointF(x, y), PointF(x, y + h), cols[0], cols[2]);
        lg.SetInterpolationColors(cols, pos, 3);
        g_gfx->FillPath(&lg, &path);
    }

    /* 顶部高光、底部暗边与内高光 */
    {
        GraphicsState st = g_gfx->Save();
        g_gfx->SetClip(&path);
        {
            Color glCols[3] = {
                gfx_rgba(255, 255, 255, enabled ? 108 : 40),
                gfx_rgba(255, 255, 255, 0),
                gfx_rgba(255, 255, 255, 0)
            };
            REAL glPos[3] = { 0.0f, 0.42f, 1.0f };
            LinearGradientBrush gloss(PointF(x, y + 1.0f), PointF(x, y + h),
                                      glCols[0], glCols[2]);
            gloss.SetInterpolationColors(glCols, glPos, 3);
            g_gfx->FillPath(&gloss, &path);
        }
        {
            SolidBrush darkBand(gfx_rgba(4, 8, 22, enabled ? 92 : 54));
            g_gfx->FillRectangle(&darkBand, x + 1.0f, y + h - 4.5f, w - 2.0f, 4.5f);
        }
        {
            SolidBrush rimLight(gfx_rgba(255, 255, 255, enabled ? 46 : 18));
            g_gfx->FillRectangle(&rimLight, x + 2.0f, y + h - 5.5f, w - 4.0f, 1.2f);
        }
        g_gfx->Restore(st);
    }

    /* 描边 */
    {
        LinearGradientBrush border(PointF(x, y), PointF(x, y + h),
                                   borderTop, borderBot);
        Pen pen(&border, 1.7f);
        g_gfx->DrawPath(&pen, &path);
    }

    /* 文本：沿用原 GDI 字体与 DrawTextW 渲染，保证清晰不糊 */
    if (label && label[0]) {
        gdi_draw_text_rect(label, g_hfonts[GFX_FONT_BUTTON],
                           RGB(textC.GetR(), textC.GetG(), textC.GetB()),
                           (int)x, (int)y, (int)w, (int)h,
                           DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

/* ---------------- 文本 ---------------- */

void gfx_register_fonts(HFONT title, HFONT normalFont, HFONT smallFont,
                        HFONT button, HFONT big, HFONT huge)
{
    g_hfonts[GFX_FONT_TITLE] = title;
    g_hfonts[GFX_FONT_NORMAL] = normalFont;
    g_hfonts[GFX_FONT_SMALL] = smallFont;
    g_hfonts[GFX_FONT_BUTTON] = button;
    g_hfonts[GFX_FONT_BIG] = big;
    g_hfonts[GFX_FONT_HUGE] = huge;
}

static Font* font_for_hfont(HFONT hf)
{
    int i;
    for (i = 0; i < GFX_FONT_COUNT; i++) {
        if (g_hfonts[i] && g_hfonts[i] == hf) return g_fonts[i];
    }
    return g_fonts[GFX_FONT_NORMAL];
}

static Font* font_for_size(int pixel_size)
{
    int key = pixel_size;
    if (key < 8) key = 8;
    if (key > 96) key = 96;
    if (!g_sizeFonts) {
        g_sizeFonts = new std::map<int, Font*>();
    }
    std::map<int, Font*>::iterator it = g_sizeFonts->find(key);
    if (it != g_sizeFonts->end()) return it->second;
    Font* f = new Font(g_family, (float)key, FontStyleBold, UnitPixel);
    (*g_sizeFonts)[key] = f;
    return f;
}

/* 将文本按 '\n' 分行，并在矩形内绘制 */
static void draw_text_lines(Font* font, const Color& color, Color shadowCol, float shadowDy,
                            const wchar_t* text, float x, float y, float w, float h, UINT flags)
{
    int lineCount = 1, i;
    const wchar_t* p;
    float lineH;
    bool vcenter = (flags & DT_VCENTER) != 0;
    StringAlignment align = StringAlignmentNear;
    if (flags & DT_CENTER) align = StringAlignmentCenter;
    else if (flags & DT_RIGHT) align = StringAlignmentFar;

    if (!g_gfx || !font || !text) return;
    for (p = text; *p; p++) if (*p == L'\n') lineCount++;
    {
        float startY = y;
        if (lineCount > 1) {
            float natural = font->GetSize() * 1.48f;
            if (natural > h / (float)lineCount) natural = h / (float)lineCount;
            lineH = natural;
            if (vcenter) startY = y + (h - lineH * (float)lineCount) * 0.5f;
        } else {
            lineH = h;
        }

    /* 拆行绘制 */
        const wchar_t* seg = text;
        for (i = 0; i < lineCount; i++) {
            wchar_t buf[512];
            int n = 0;
            while (seg[n] && seg[n] != L'\n' && n < 510) {
                buf[n] = seg[n];
                n++;
            }
            buf[n] = L'\0';
            {
                StringFormat sf;
                float ly = startY + (float)i * lineH;
                bool wrap = ((flags & DT_WORDBREAK) != 0 && lineCount == 1);
                if (!wrap) sf.SetFormatFlags(StringFormatFlagsNoWrap);
                sf.SetAlignment(align);
                sf.SetLineAlignment(vcenter ? StringAlignmentCenter : StringAlignmentNear);
                if (shadowCol.GetA() > 0) {
                    SolidBrush sh(shadowCol);
                    RectF r(x, ly + shadowDy, w, lineH);
                    g_gfx->DrawString(buf, -1, font, r, &sf, &sh);
                }
                {
                    SolidBrush br(color);
                    RectF r(x, ly, w, lineH);
                    g_gfx->DrawString(buf, -1, font, r, &sf, &br);
                }
            }
            seg += n;
            if (*seg == L'\n') seg++;
        }
    }
}

void gfx_text_hfont(HDC dc, HFONT font, COLORREF color, const wchar_t* text,
                    int x, int y, int w, int h, UINT flags)
{
    (void)dc;
    if (!g_gfx || !text || !text[0]) return;
    /* 与原界面完全一致的 GDI 文字渲染 */
    gdi_draw_text_rect(text, font, color, x, y, w, h, flags);
}

void gfx_text_gold(HDC dc, GfxFontRole role, const wchar_t* text,
                   int x, int y, int w, int h, UINT flags)
{
    (void)dc;
    if (!g_gfx || !text || !text[0]) return;
    if (role < 0 || role >= GFX_FONT_COUNT) role = GFX_FONT_TITLE;
    {
        Font* f = g_fonts[role];
        Color shadowCol = gfx_rgba(6, 10, 24, 190);
        Color mainCol = gfx_rgba(255, 236, 170);
        draw_text_lines(f, shadowCol, gfx_rgba(0, 0, 0, 0), 0.0f,
                        text, (float)x, (float)y + 2.5f, (float)w, (float)h, flags);
        /* 主体：金色渐变填充的路径 */
        {
            GraphicsPath p;
            StringFormat sf(StringFormat::GenericTypographic());
            sf.SetAlignment(StringAlignmentNear);
            sf.SetLineAlignment(StringAlignmentNear);
            sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
            float size = f->GetSize();
            int style = (f->GetStyle() & FontStyleBold) ? FontStyleBold : FontStyleRegular;
            p.AddString(text, -1, g_family, style, size, PointF(0.0f, 0.0f), &sf);
            RectF b;
            p.GetBounds(&b);
            float tx, ty;
            if (flags & DT_CENTER) tx = x + (w - b.Width) * 0.5f - b.X;
            else if (flags & DT_RIGHT) tx = x + w - b.Width - b.X;
            else tx = (float)x - b.X;
            if (flags & DT_VCENTER) ty = y + (h - b.Height) * 0.5f - b.Y;
            else ty = (float)y - b.Y;
            {
                Matrix m;
                m.Translate(tx, ty);
                p.Transform(&m);
            }
            {
                Color cols[3] = {
                    gfx_rgba(255, 250, 226),
                    gfx_rgba(255, 218, 108),
                    gfx_rgba(226, 156, 34)
                };
                REAL pos[3] = { 0.0f, 0.52f, 1.0f };
                LinearGradientBrush lg(PointF((float)x, (float)y),
                                       PointF((float)x, (float)(y + h)), cols[0], cols[2]);
                lg.SetInterpolationColors(cols, pos, 3);
                g_gfx->FillPath(&lg, &p);
            }
            {
                /* 轻微外发光让金标题更醒目 */
                Pen glow(gfx_rgba(255, 210, 110, 42), 1.2f);
                g_gfx->DrawPath(&glow, &p);
            }
        }
        (void)mainCol;
    }
}

void gfx_text_fly(HDC dc, int pixel_size, const wchar_t* text,
                  float cx, float cy, float scale, float alpha)
{
    Font* f;
    GraphicsPath p;
    StringFormat sf(StringFormat::GenericTypographic());
    (void)dc; (void)scale;
    if (!g_gfx || !text || !text[0] || alpha <= 0.01f) return;
    f = font_for_size(pixel_size);
    sf.SetAlignment(StringAlignmentNear);
    sf.SetLineAlignment(StringAlignmentNear);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    {
        int style = FontStyleBold;
        p.AddString(text, -1, g_family, style, (float)pixel_size, PointF(0.0f, 0.0f), &sf);
    }
    {
        RectF b;
        p.GetBounds(&b);
        Matrix m;
        m.Translate(cx - b.X - b.Width * 0.5f, cy - b.Y - b.Height * 0.5f);
        p.Transform(&m);
    }
    /* 深色描边（外圈加粗） */
    {
        Pen outline(gfx_rgba(46, 26, 6, (int)(220 * alpha)), 5.0f);
        outline.SetLineJoin(LineJoinRound);
        g_gfx->DrawPath(&outline, &p);
        Pen outline2(gfx_rgba(20, 12, 4, (int)(170 * alpha)), 7.5f);
        outline2.SetLineJoin(LineJoinRound);
        g_gfx->DrawPath(&outline2, &p);
        /* 先画粗再画细，让最外圈深色保留 */
        Pen inner(gfx_rgba(46, 26, 6, (int)(220 * alpha)), 4.5f);
        inner.SetLineJoin(LineJoinRound);
        g_gfx->DrawPath(&inner, &p);
    }
    /* 金色渐变填充 */
    {
        Color cols[2] = {
            withAlpha(gfx_rgba(255, 250, 220), (int)(255 * alpha)),
            withAlpha(gfx_rgba(255, 190, 70), (int)(255 * alpha))
        };
        REAL pos[2] = { 0.0f, 1.0f };
        RectF b;
        p.GetBounds(&b);
        LinearGradientBrush lg(PointF(b.X, b.Y), PointF(b.X, b.Y + b.Height), cols[0], cols[1]);
        lg.SetInterpolationColors(cols, pos, 2);
        g_gfx->FillPath(&lg, &p);
    }
}

/* ---------------- 进度条 ---------------- */

void gfx_progress_bar(HDC dc, int x, int y, int w, int h,
                      float ratio, float pulse,
                      const float* marks, int markCount)
{
    GraphicsPath track;
    float fw;
    int mi;
    (void)dc;
    if (!g_gfx) return;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    gfx_make_round_rect(&track, (float)x, (float)y, (float)w, (float)h, h * 0.5f);
    {
        SolidBrush tb(gfx_rgba(10, 15, 34, 230));
        g_gfx->FillPath(&tb, &track);
        Pen tp(gfx_rgba(70, 88, 138, 200), 1.2f);
        g_gfx->DrawPath(&tp, &track);
    }
    fw = (float)(w - 4) * ratio;
    if (fw > 1.0f) {
        GraphicsPath fill;
        bool full = (ratio >= 0.999f);
        int i;
        gfx_make_round_rect(&fill, (float)x + 2.0f, (float)y + 2.0f, fw, (float)(h - 4), (h - 4) * 0.5f);
        if (full) {
            /* 满格发光 */
            for (i = 1; i <= 3; i++) {
                GraphicsPath gp;
                Pen pen(gfx_rgba(120, 255, 190, (int)(18 + pulse * 26)), 2.0f + i * 1.2f);
                gfx_make_round_rect(&gp, x + 2.0f - i * 1.2f, y + 1.0f - i * 1.0f,
                                    fw + i * 2.4f, (float)(h - 4) + i * 2.0f, (h - 4) * 0.5f + i);
                g_gfx->DrawPath(&pen, &gp);
            }
        }
        {
            Color cols[2];
            if (full) {
                cols[0] = gfx_rgba(150, 250, 190);
                cols[1] = gfx_rgba(28, 160, 100);
            } else {
                cols[0] = gfx_rgba(110, 205, 255);
                cols[1] = gfx_rgba(40, 106, 226);
            }
            LinearGradientBrush lg(PointF((float)x, (float)y), PointF((float)x, (float)(y + h)), cols[0], cols[1]);
            g_gfx->FillPath(&lg, &fill);
        }
        {
            GraphicsState st = g_gfx->Save();
            g_gfx->SetClip(&fill);
            /* 顶部高光 */
            SolidBrush gloss(gfx_rgba(255, 255, 255, 76));
            g_gfx->FillRectangle(&gloss, (float)x + 2.0f, (float)y + 2.0f, fw, (h - 4) * 0.45f);
            /* 高光扫动 */
            {
                float t = (float)fmod((double)(gfx_now_ms() % 2600), 2600.0) / 2600.0f;
                float sx = (float)x + 2.0f + (fw + 60.0f) * t - 30.0f;
                PointF strip[4] = {
                    PointF(sx, (float)y), PointF(sx + 16.0f, (float)y),
                    PointF(sx + 6.0f, (float)(y + h)), PointF(sx - 10.0f, (float)(y + h))
                };
                SolidBrush sb(gfx_rgba(255, 255, 255, 62));
                g_gfx->FillPolygon(&sb, strip, 4);
            }
            g_gfx->Restore(st);
        }
    }

    /* 星级里程碑：沿进度条绘制 1/2/3 星节点，达成后点亮并带脉冲光环 */
    if (marks && markCount > 0) {
        for (mi = 0; mi < markCount; mi++) {
            float m = marks[mi];
            float xm, cy;
            bool reached;
            if (m < 0.0f) m = 0.0f;
            if (m > 1.0f) m = 1.0f;
            xm = (float)x + 2.0f + (float)(w - 4) * m;
            cy = (float)y + (float)h * 0.5f;
            reached = (ratio >= m - 0.0008f);

            /* 节点底牌 */
            {
                SolidBrush badge(gfx_rgba(10, 15, 34, 235));
                g_gfx->FillEllipse(&badge, xm - 10.5f, cy - 10.5f, 21.0f, 21.0f);
            }
            if (reached) {
                int k;
                for (k = 2; k >= 1; k--) {
                    Pen glow(gfx_rgba(255, 214, 96, (int)(26 + 22 * pulse)), 2.0f + k * 2.2f);
                    g_gfx->DrawEllipse(&glow, xm - 10.0f - k * 1.2f, cy - 10.0f - k * 1.2f,
                                       20.0f + k * 2.4f, 20.0f + k * 2.4f);
                }
                {
                    Pen ring(gfx_rgba(255, 226, 130, (int)(180 + 60 * pulse)), 1.8f);
                    g_gfx->DrawEllipse(&ring, xm - 10.0f, cy - 10.0f, 20.0f, 20.0f);
                }
                gfx_draw_star(dc, xm, cy, 7.6f, 1, 0.0f, 1.0f, 0.9f);
            } else {
                Pen ring(gfx_rgba(132, 152, 198, 230), 1.5f);
                g_gfx->DrawEllipse(&ring, xm - 10.0f, cy - 10.0f, 20.0f, 20.0f);
                /* 未达成星：银色暗星，保证在深色进度条上清晰可辨 */
                {
                    PointF pts[10];
                    int k;
                    for (k = 0; k < 10; k++) {
                        double ang = -GFX_PI / 2.0 + k * GFX_PI / 5.0;
                        double rr = (k % 2 == 0) ? 7.4 : 7.4 * 0.44;
                        pts[k] = PointF((float)(xm + cos(ang) * rr), (float)(cy + sin(ang) * rr));
                    }
                    SolidBrush sb(gfx_rgba(88, 104, 144, 245));
                    g_gfx->FillPolygon(&sb, pts, 10);
                    Pen sp(gfx_rgba(184, 202, 236, 240), 1.25f);
                    sp.SetLineJoin(LineJoinRound);
                    g_gfx->DrawPolygon(&sp, pts, 10);
                    SolidBrush hl(gfx_rgba(220, 232, 255, 110));
                    g_gfx->FillEllipse(&hl, xm - 3.2f, cy - 4.0f, 3.6f, 2.6f);
                }
            }
        }
    }
}

/* ---------------- 选关任务弹窗装饰 ---------------- */

void gfx_popup_panel(HDC dc, int x1, int y1, int x2, int y2, int radius)
{
    float w = (float)(x2 - x1), h = (float)(y2 - y1);
    int i;
    if (!g_gfx) return;

    /* 底部宽柔投影（在面板下方铺开） */
    for (i = 5; i >= 1; i--) {
        GraphicsPath sp;
        SolidBrush sb(gfx_rgba(2, 5, 14, 12 + (5 - i) * 2));
        gfx_make_round_rect(&sp, x1 - 3.0f - i * 2.0f, y1 + 12.0f,
                            w + 6.0f + i * 4.0f, h + 6.0f + i * 4.5f,
                            (float)radius + 3.0f + i);
        g_gfx->FillPath(&sb, &sp);
    }

    /* 主体玻璃面板（自带柔和投影、外发光、顶部内高光与渐变描边） */
    gfx_glass_card(dc, x1, y1, x2, y2, radius, GFX_ACCENT_BLUE, 1, 1, 1.0f);

    /* 外圈蓝色柔光层 */
    for (i = 1; i <= 4; i++) {
        GraphicsPath gp;
        Pen pen(gfx_rgba(112, 172, 255, 30 - i * 6), 2.0f + i * 2.2f);
        gfx_make_round_rect(&gp, x1 - i * 2.4f, y1 - i * 2.4f,
                            w + i * 4.8f, h + i * 4.8f, radius + i * 2.4f);
        g_gfx->DrawPath(&pen, &gp);
    }

    /* 双层细描边：外层蓝（glass_card 已有），内层金到青的微弱渐变 */
    {
        GraphicsPath inner;
        LinearGradientBrush lg(PointF((float)x1, (float)y1), PointF((float)x1, (float)y2),
                               gfx_rgba(255, 226, 144, 108), gfx_rgba(120, 226, 255, 78));
        Pen pen(&lg, 1.35f);
        gfx_make_round_rect(&inner, x1 + 4.5f, y1 + 4.5f, w - 9.0f, h - 9.0f, radius - 4.5f);
        g_gfx->DrawPath(&pen, &inner);
    }
    {
        GraphicsPath inner2;
        Pen pen(gfx_rgba(210, 232, 255, 26), 1.0f);
        gfx_make_round_rect(&inner2, x1 + 7.5f, y1 + 7.5f, w - 15.0f, h - 15.0f, radius - 7.5f);
        g_gfx->DrawPath(&pen, &inner2);
    }

    gfx_popup_texture(dc, x1, y1, x2, y2, radius);
}

void gfx_popup_texture(HDC dc, int x1, int y1, int x2, int y2, int radius)
{
    GraphicsPath clip;
    int i;
    unsigned int seed = 0x5A17C3u;
    (void)dc;
    if (!g_gfx) return;
    gfx_make_round_rect(&clip, (float)x1, (float)y1, (float)(x2 - x1), (float)(y2 - y1), (float)radius);
    {
        GraphicsState st = g_gfx->Save();
        g_gfx->SetClip(&clip);
        /* 极淡斜向微光条 */
        for (i = 0; i < 3; i++) {
            float bx = (float)x1 + 60.0f + i * 150.0f;
            PointF band[4] = {
                PointF(bx, (float)y1), PointF(bx + 46.0f, (float)y1),
                PointF(bx - 90.0f, (float)y2), PointF(bx - 136.0f, (float)y2)
            };
            SolidBrush sb(gfx_rgba(190, 220, 255, i == 1 ? 10 : 7));
            g_gfx->FillPolygon(&sb, band, 4);
        }
        /* 细星点 */
        for (i = 0; i < 52; i++) {
            float fx, fy, sz;
            int a;
            seed = seed * 1103515245u + 12345u;
            fx = (float)x1 + 10.0f + (float)((seed >> 8) % (unsigned)(x2 - x1 - 20));
            seed = seed * 1103515245u + 12345u;
            fy = (float)y1 + 10.0f + (float)((seed >> 8) % (unsigned)(y2 - y1 - 20));
            seed = seed * 1103515245u + 12345u;
            sz = 0.6f + (float)((seed >> 8) % 10) / 10.0f;
            seed = seed * 1103515245u + 12345u;
            a = 28 + (int)((seed >> 8) % 70);
            SolidBrush sb(gfx_rgba(210, 230, 255, a));
            g_gfx->FillEllipse(&sb, fx, fy, sz, sz);
        }
        g_gfx->Restore(st);
    }
}

void gfx_popup_title_glow(HDC dc, float cx, float cy, float rx, float ry, float alpha)
{
    int i;
    (void)dc;
    if (!g_gfx || alpha <= 0.01f) return;
    for (i = 0; i < 10; i++) {
        float k = 1.0f - i * 0.085f;
        SolidBrush sb(gfx_rgba(255, 206, 104, (int)(14 * alpha)));
        g_gfx->FillEllipse(&sb, cx - rx * k, cy - ry * k, rx * 2.0f * k, ry * 2.0f * k);
    }
}

void gfx_popup_title_badge(HDC dc, int x1, int y1, int x2, int y2, int radius)
{
    GraphicsPath p;
    float w = (float)(x2 - x1), h = (float)(y2 - y1);
    (void)dc;
    if (!g_gfx) return;
    gfx_make_round_rect(&p, (float)x1, (float)y1, w, h, (float)radius);
    {
        Color cols[3] = {
            gfx_rgba(44, 60, 108, 228),
            gfx_rgba(24, 34, 70, 232),
            gfx_rgba(14, 20, 46, 238)
        };
        REAL pos[3] = { 0.0f, 0.5f, 1.0f };
        LinearGradientBrush lg(PointF((float)x1, (float)y1), PointF((float)x1, (float)y2), cols[0], cols[2]);
        lg.SetInterpolationColors(cols, pos, 3);
        g_gfx->FillPath(&lg, &p);
    }
    {
        GraphicsState st = g_gfx->Save();
        g_gfx->SetClip(&p);
        Color gc[3] = { gfx_rgba(255, 240, 200, 44), gfx_rgba(255, 240, 200, 0), gfx_rgba(255, 240, 200, 0) };
        REAL gp[3] = { 0.0f, 0.48f, 1.0f };
        LinearGradientBrush gloss(PointF((float)x1, (float)y1), PointF((float)x1, (float)y2), gc[0], gc[2]);
        gloss.SetInterpolationColors(gc, gp, 3);
        g_gfx->FillPath(&gloss, &p);
        g_gfx->Restore(st);
    }
    {
        LinearGradientBrush border(PointF((float)x1, (float)y1), PointF((float)x1, (float)y2),
                                   gfx_rgba(255, 224, 140, 170), gfx_rgba(120, 190, 255, 96));
        Pen pen(&border, 1.5f);
        g_gfx->DrawPath(&pen, &p);
    }
    {
        Pen inner(gfx_rgba(255, 255, 255, 46), 1.0f);
        GraphicsPath ip;
        gfx_make_round_rect(&ip, x1 + 2.5f, y1 + 2.5f, w - 5.0f, h - 5.0f, (float)radius - 2.5f);
        g_gfx->DrawPath(&inner, &ip);
    }
}

void gfx_popup_card(HDC dc, int x1, int y1, int x2, int y2, int radius)
{
    GraphicsPath p;
    float w = (float)(x2 - x1), h = (float)(y2 - y1);
    (void)dc;
    if (!g_gfx) return;
    /* 轻微落影 */
    {
        GraphicsPath sp;
        SolidBrush sb(gfx_rgba(2, 5, 14, 70));
        gfx_make_round_rect(&sp, (float)x1, (float)y1 + 2.5f, w, h, (float)radius);
        g_gfx->FillPath(&sb, &sp);
    }
    gfx_make_round_rect(&p, (float)x1, (float)y1, w, h, (float)radius);
    {
        Color cols[2] = { gfx_rgba(24, 34, 66, 222), gfx_rgba(11, 17, 38, 232) };
        LinearGradientBrush lg(PointF((float)x1, (float)y1), PointF((float)x1, (float)y2), cols[0], cols[1]);
        g_gfx->FillPath(&lg, &p);
    }
    {
        GraphicsState st = g_gfx->Save();
        g_gfx->SetClip(&p);
        Color gc[3] = { gfx_rgba(190, 220, 255, 30), gfx_rgba(190, 220, 255, 0), gfx_rgba(190, 220, 255, 0) };
        REAL gp[3] = { 0.0f, 0.42f, 1.0f };
        LinearGradientBrush gloss(PointF((float)x1, (float)y1), PointF((float)x1, (float)y2), gc[0], gc[2]);
        gloss.SetInterpolationColors(gc, gp, 3);
        g_gfx->FillPath(&gloss, &p);
        g_gfx->Restore(st);
    }
    {
        LinearGradientBrush border(PointF((float)x1, (float)y1), PointF((float)x1, (float)y2),
                                   gfx_rgba(126, 166, 232, 170), gfx_rgba(50, 70, 118, 150));
        Pen pen(&border, 1.35f);
        g_gfx->DrawPath(&pen, &p);
    }
    {
        Pen inner(gfx_rgba(255, 255, 255, 34), 1.0f);
        GraphicsPath ip;
        gfx_make_round_rect(&ip, x1 + 2.0f, y1 + 2.0f, w - 4.0f, h - 4.0f, (float)radius - 2.0f);
        g_gfx->DrawPath(&inner, &ip);
    }
}

void gfx_popup_icon_badge(HDC dc, float cx, float cy, float radius,
                          COLORREF accent, float alpha)
{
    Color ac = gfx_color(accent);
    (void)dc;
    if (!g_gfx) return;
    /* 外发光 */
    {
        int i;
        for (i = 3; i >= 1; i--) {
            SolidBrush gb(withAlpha(ac, (int)(18 * alpha)));
            float rr = radius + i * 2.4f;
            g_gfx->FillEllipse(&gb, cx - rr, cy - rr, rr * 2.0f, rr * 2.0f);
        }
    }
    /* 深色圆底 */
    {
        SolidBrush bg(gfx_rgba(12, 20, 44, (int)(238 * alpha)));
        g_gfx->FillEllipse(&bg, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
        LinearGradientBrush gloss(PointF(cx, cy - radius), PointF(cx, cy + radius),
                                  gfx_rgba(140, 190, 255, (int)(38 * alpha)),
                                  gfx_rgba(140, 190, 255, 0));
        g_gfx->FillEllipse(&gloss, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    }
    /* 描边 */
    {
        Pen ring(withAlpha(ac, (int)(205 * alpha)), 1.6f);
        g_gfx->DrawEllipse(&ring, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
        Pen inner(gfx_rgba(255, 255, 255, (int)(56 * alpha)), 1.0f);
        g_gfx->DrawEllipse(&inner, cx - radius + 2.2f, cy - radius + 2.2f,
                           (radius - 2.2f) * 2.0f, (radius - 2.2f) * 2.0f);
    }
}

void gfx_popup_hourglass(HDC dc, float cx, float cy, float size, COLORREF color, float alpha)
{
    Color col = gfx_color(color);
    float halfH = size * 0.5f;
    float halfW = size * 0.34f;
    PointF topGlass[4], botGlass[4];
    (void)dc;
    if (!g_gfx) return;
    topGlass[0] = PointF(cx - halfW, cy - halfH + 1.4f);
    topGlass[1] = PointF(cx + halfW, cy - halfH + 1.4f);
    topGlass[2] = PointF(cx + 1.5f, cy - 0.5f);
    topGlass[3] = PointF(cx - 1.5f, cy - 0.5f);
    botGlass[0] = PointF(cx - 1.5f, cy + 0.5f);
    botGlass[1] = PointF(cx + 1.5f, cy + 0.5f);
    botGlass[2] = PointF(cx + halfW, cy + halfH - 1.4f);
    botGlass[3] = PointF(cx - halfW, cy + halfH - 1.4f);

    /* 玻璃体填充（极淡） */
    SolidBrush glassFill(withAlpha(col, (int)(28 * alpha)));
    g_gfx->FillPolygon(&glassFill, topGlass, 4);
    g_gfx->FillPolygon(&glassFill, botGlass, 4);
    /* 玻璃轮廓与上下框 */
    {
        Pen pen(withAlpha(col, (int)(235 * alpha)), 1.45f);
        pen.SetLineJoin(LineJoinRound);
        g_gfx->DrawPolygon(&pen, topGlass, 4);
        g_gfx->DrawPolygon(&pen, botGlass, 4);
        g_gfx->DrawLine(&pen, cx - halfW - 1.5f, cy - halfH, cx + halfW + 1.5f, cy - halfH);
        g_gfx->DrawLine(&pen, cx - halfW - 1.5f, cy + halfH, cx + halfW + 1.5f, cy + halfH);
    }
    /* 沙子（暖金色） */
    {
        PointF sandTop[3] = { PointF(cx - 2.9f, cy - 2.8f), PointF(cx + 2.9f, cy - 2.8f), PointF(cx, cy - 0.8f) };
        PointF sandBot[3] = { PointF(cx - 3.8f, cy + halfH - 2.2f), PointF(cx + 3.8f, cy + halfH - 2.2f), PointF(cx, cy + 1.7f) };
        SolidBrush sand(gfx_rgba(255, 214, 110, (int)(240 * alpha)));
        g_gfx->FillPolygon(&sand, sandBot, 3);
        SolidBrush sand2(gfx_rgba(255, 232, 160, (int)(240 * alpha)));
        g_gfx->FillPolygon(&sand2, sandTop, 3);
        Pen stream(gfx_rgba(255, 222, 132, (int)(200 * alpha)), 1.0f);
        g_gfx->DrawLine(&stream, cx, cy, cx, cy + 1.8f);
    }
    /* 左上高光 */
    {
        Pen hl(gfx_rgba(255, 255, 255, (int)(130 * alpha)), 1.0f);
        g_gfx->DrawLine(&hl, cx - halfW + 1.2f, cy - halfH + 2.4f, cx - 1.8f, cy - 2.0f);
    }
}

void gfx_popup_rail(HDC dc, float x1, float x2, float y, float alpha)
{
    float x;
    (void)dc;
    if (!g_gfx) return;
    /* 柔和光轨底 */
    {
        Pen glow(gfx_rgba(255, 214, 120, (int)(34 * alpha)), 6.0f);
        g_gfx->DrawLine(&glow, x1, y, x2, y);
        Pen base(gfx_rgba(150, 182, 236, (int)(92 * alpha)), 1.5f);
        g_gfx->DrawLine(&base, x1, y, x2, y);
    }
    /* 金色虚线段 */
    for (x = x1 + 4.0f; x + 6.0f < x2; x += 11.0f) {
        Pen dash(gfx_rgba(255, 222, 132, (int)(185 * alpha)), 1.7f);
        g_gfx->DrawLine(&dash, x, y, x + 6.0f, y);
    }
}

void gfx_popup_milestone_glow(HDC dc, float cx, float cy, float radius, float alpha)
{
    int i;
    (void)dc;
    if (!g_gfx || alpha <= 0.01f) return;
    for (i = 0; i < 6; i++) {
        float rr = radius * (1.0f - i * 0.11f);
        SolidBrush sb(gfx_rgba(255, 212, 104, (int)(14 * alpha)));
        g_gfx->FillEllipse(&sb, cx - rr, cy - rr * 0.72f, rr * 2.0f, rr * 1.44f);
    }
}

void gfx_popup_start_fx(HDC dc, const RECT* rc, const wchar_t* label,
                        int hover, int pressed, ULONGLONG now_ms)
{
    float dy = pressed ? 2.0f : (hover ? -1.0f : 0.0f);
    float x, y, w, h;
    (void)dc; (void)label;
    if (!g_gfx || !rc) return;
    x = (float)rc->left;
    y = (float)rc->top + dy;
    w = (float)(rc->right - rc->left);
    h = (float)(rc->bottom - rc->top);

    /* 绿色柔和外发光 */
    {
        int i;
        for (i = 3; i >= 1; i--) {
            GraphicsPath gp;
            Pen pen(gfx_rgba(120, 255, 180, (hover ? 42 : 24) - i * 5), 2.0f + i * 2.0f);
            gfx_make_round_rect(&gp, x - i * 1.8f, y - i * 1.8f,
                                w + i * 3.6f, h + i * 3.6f, 12.0f + i * 1.8f);
            g_gfx->DrawPath(&pen, &gp);
        }
    }

    /* hover 扫光 */
    if (hover) {
        GraphicsPath clip;
        GraphicsState st;
        float t, bx;
        gfx_make_round_rect(&clip, x, y, w, h, 12.0f);
        st = g_gfx->Save();
        g_gfx->SetClip(&clip);
        t = (float)fmod((double)(now_ms % 950), 950.0) / 950.0f;
        bx = x + (w + 90.0f) * t - 45.0f;
        {
            Color cols[3] = {
                gfx_rgba(255, 255, 255, 0),
                gfx_rgba(255, 255, 255, 108),
                gfx_rgba(255, 255, 255, 0)
            };
            REAL pos[3] = { 0.0f, 0.5f, 1.0f };
            LinearGradientBrush lg(PointF(bx - 22.0f, y), PointF(bx + 22.0f, y), cols[0], cols[2]);
            lg.SetInterpolationColors(cols, pos, 3);
            PointF band[4] = {
                PointF(bx - 8.0f, y), PointF(bx + 12.0f, y),
                PointF(bx - 2.0f, y + h), PointF(bx - 22.0f, y + h)
            };
            g_gfx->FillPolygon(&lg, band, 4);
        }
        g_gfx->Restore(st);
    }

    /* 左侧播放三角图标（白色立体高光） */
    {
        float ix = x + 40.0f;
        float cy = y + h * 0.5f;
        PointF tri[3] = {
            PointF(ix - 4.6f, cy - 6.6f),
            PointF(ix + 5.6f, cy),
            PointF(ix - 4.6f, cy + 6.6f)
        };
        PointF triShadow[3] = {
            PointF(ix - 3.6f, cy - 4.8f),
            PointF(ix + 6.6f, cy + 1.8f),
            PointF(ix - 3.6f, cy + 8.4f)
        };
        SolidBrush glow(gfx_rgba(200, 255, 225, 64));
        g_gfx->FillEllipse(&glow, ix - 11.0f, cy - 11.0f, 22.0f, 22.0f);
        SolidBrush shadow(gfx_rgba(4, 30, 18, 120));
        g_gfx->FillPolygon(&shadow, triShadow, 3);
        {
            LinearGradientBrush lg(PointF(ix - 5.0f, cy - 7.0f), PointF(ix + 6.0f, cy + 7.0f),
                                   gfx_rgba(255, 255, 255, 255),
                                   gfx_rgba(206, 255, 230, 255));
            g_gfx->FillPolygon(&lg, tri, 3);
        }
        Pen outline(gfx_rgba(10, 78, 48, 190), 1.0f);
        outline.SetLineJoin(LineJoinRound);
        g_gfx->DrawPolygon(&outline, tri, 3);
        SolidBrush hl(gfx_rgba(255, 255, 255, 210));
        g_gfx->FillEllipse(&hl, ix - 3.6f, cy - 4.2f, 2.4f, 2.0f);
    }
}

/* ---------------- 棋盘槽位 ---------------- */

static void build_board_slot(int board_x, int board_y, int cell, int cols, int rows)
{
    const int margin = 14;
    int W = cols * cell + margin * 2;
    int H = rows * cell + margin * 2;
    int r, c;
    g_board = new Bitmap(W, H, PixelFormat32bppPARGB);
    Graphics b(g_board);
    b.SetSmoothingMode(SmoothingModeAntiAlias);

    /* 外框微发光 */
    {
        int i;
        for (i = 1; i <= 4; i++) {
            GraphicsPath gp;
            Pen pen(gfx_rgba(96, 160, 255, 34 - i * 6), 2.0f + i * 1.4f);
            gfx_make_round_rect(&gp, (float)margin - i * 1.4f, (float)margin - i * 1.4f,
                                (float)(cols * cell) + i * 2.8f, (float)(rows * cell) + i * 2.8f, 18.0f + i);
            b.DrawPath(&pen, &gp);
        }
    }
    /* 外框主体 */
    {
        GraphicsPath frame;
        gfx_make_round_rect(&frame, (float)(margin - 6), (float)(margin - 6),
                            (float)(cols * cell + 12), (float)(rows * cell + 12), 16.0f);
        LinearGradientBrush lg(Point(margin - 6, margin - 6), Point(margin - 6, margin + rows * cell + 6),
                               gfx_rgba(10, 14, 34), gfx_rgba(18, 24, 54));
        b.FillPath(&lg, &frame);
        Pen pen(&lg, 2.0f);
        LinearGradientBrush border(Point(margin - 6, margin - 6), Point(margin - 6, margin + rows * cell + 6),
                                   gfx_rgba(92, 118, 186, 230), gfx_rgba(34, 46, 88, 230));
        Pen bp(&border, 1.8f);
        b.DrawPath(&bp, &frame);
    }

    /* 格子凹槽 */
    for (r = 0; r < rows; r++) {
        for (c = 0; c < cols; c++) {
            float x = (float)(margin + c * cell);
            float y = (float)(margin + r * cell);
            GraphicsPath cp;
            bool alt = ((r + c) & 1) != 0;
            gfx_make_round_rect(&cp, x + 2.0f, y + 2.0f, (float)cell - 4.0f, (float)cell - 4.0f, 9.0f);
            {
                Color top = alt ? gfx_rgba(16, 23, 48) : gfx_rgba(19, 27, 56);
                Color bot = alt ? gfx_rgba(27, 37, 72) : gfx_rgba(31, 42, 80);
                LinearGradientBrush lg(PointF(x, y), PointF(x, y + (float)cell), top, bot);
                b.FillPath(&lg, &cp);
            }
            {
                /* 内阴影：上/左暗边，下/右微亮边，营造凹陷感 */
                GraphicsState st = b.Save();
                b.SetClip(&cp);
                SolidBrush topShadow(gfx_rgba(4, 7, 18, 120));
                b.FillRectangle(&topShadow, x + 2.0f, y + 2.0f, (float)cell - 4.0f, 3.0f);
                SolidBrush leftShadow(gfx_rgba(4, 7, 18, 80));
                b.FillRectangle(&leftShadow, x + 2.0f, y + 2.0f, 2.5f, (float)cell - 4.0f);
                SolidBrush bottomLight(gfx_rgba(120, 160, 240, 30));
                b.FillRectangle(&bottomLight, x + 3.0f, y + (float)cell - 6.0f, (float)cell - 6.0f, 1.5f);
                /* 星空细点 */
                if (((r * 7 + c * 13) % 5) == 0) {
                    SolidBrush star(gfx_rgba(200, 220, 255, 42));
                    float sx = x + 8.0f + (float)((r * 31 + c * 17) % (cell - 18));
                    float sy = y + 8.0f + (float)((r * 13 + c * 29) % (cell - 18));
                    b.FillEllipse(&star, sx, sy, 1.6f, 1.6f);
                }
                b.Restore(st);
            }
            {
                Pen edge(gfx_rgba(6, 9, 22, 160), 1.2f);
                b.DrawPath(&edge, &cp);
            }
        }
    }
}

void gfx_board_slot(HDC dc, int board_x, int board_y, int cell,
                    int cols, int rows, float alpha)
{
    (void)dc;
    if (!g_gfx) return;
    if (!g_board || g_boardX != board_x || g_boardY != board_y ||
        g_boardCell != cell || g_boardCols != cols || g_boardRows != rows) {
        if (g_board) { delete g_board; g_board = NULL; }
        build_board_slot(board_x, board_y, cell, cols, rows);
        g_boardX = board_x; g_boardY = board_y; g_boardCell = cell;
        g_boardCols = cols; g_boardRows = rows;
    }
    if (!g_board) return;
    {
        int margin = 14;
        if (alpha >= 0.999f) {
            g_gfx->DrawImage(g_board, board_x - margin, board_y - margin);
        } else {
            ImageAttributes ia;
            ColorMatrix cm = {
                1, 0, 0, 0, 0,
                0, 1, 0, 0, 0,
                0, 0, 1, 0, 0,
                0, 0, 0, alpha, 0,
                0, 0, 0, 0, 1
            };
            ia.SetColorMatrix(&cm);
            g_gfx->DrawImage(g_board, RectF((float)(board_x - margin), (float)(board_y - margin),
                                           (float)g_board->GetWidth(), (float)g_board->GetHeight()),
                             (float)margin, (float)margin, (float)(cols * cell), (float)(rows * cell),
                             UnitPixel, &ia);
        }
    }
}

void gfx_cell_frame(HDC dc, int x1, int y1, int x2, int y2,
                    COLORREF color, int width, float alpha)
{
    GraphicsPath p;
    (void)dc;
    if (!g_gfx) return;
    gfx_make_round_rect(&p, (float)x1, (float)y1, (float)(x2 - x1), (float)(y2 - y1), 9.0f);
    {
        Pen pen(withAlpha(gfx_color(color), (int)(255 * alpha)), (float)width);
        pen.SetLineJoin(LineJoinRound);
        g_gfx->DrawPath(&pen, &p);
    }
    {
        Pen glow(withAlpha(gfx_color(color), (int)(80 * alpha)), (float)width + 4.0f);
        glow.SetLineJoin(LineJoinRound);
        g_gfx->DrawPath(&glow, &p);
    }
}

void gfx_selected_glow(HDC dc, int x1, int y1, int x2, int y2,
                       float pulse, float alpha)
{
    GraphicsPath p;
    int i;
    float cx = ((float)x1 + (float)x2) * 0.5f;
    float cy = ((float)y1 + (float)y2) * 0.5f;
    (void)dc;
    if (!g_gfx || alpha <= 0.01f) return;
    for (i = 3; i >= 1; i--) {
        float grow = 2.0f + i * 2.0f + pulse * 2.5f;
        GraphicsPath gp;
        Pen pen(gfx_rgba(255, 214, 96, (int)((38 - i * 8) * alpha)), 3.0f + i);
        pen.SetLineJoin(LineJoinRound);
        gfx_make_round_rect(&gp, cx - ((float)(x2 - x1) * 0.5f + grow),
                            cy - ((float)(y2 - y1) * 0.5f + grow),
                            (float)(x2 - x1) + grow * 2.0f, (float)(y2 - y1) + grow * 2.0f, 14.0f);
        g_gfx->DrawPath(&pen, &gp);
    }
    gfx_make_round_rect(&p, (float)x1 + 1.0f, (float)y1 + 1.0f,
                        (float)(x2 - x1) - 2.0f, (float)(y2 - y1) - 2.0f, 11.0f);
    {
        Pen pen(gfx_rgba(255, 226, 130, (int)(235 * alpha)), 2.6f);
        pen.SetLineJoin(LineJoinRound);
        g_gfx->DrawPath(&pen, &p);
    }
    {
        Pen inner(gfx_rgba(255, 250, 220, (int)(150 * alpha)), 1.2f);
        inner.SetLineJoin(LineJoinRound);
        gfx_make_round_rect(&p, (float)x1 + 4.0f, (float)y1 + 4.0f,
                            (float)(x2 - x1) - 8.0f, (float)(y2 - y1) - 8.0f, 8.0f);
        g_gfx->DrawPath(&inner, &p);
    }
}

void gfx_hint_frame(HDC dc, int x1, int y1, int x2, int y2,
                    float pulse, float alpha)
{
    GraphicsPath p;
    int i;
    float grow = 1.0f + pulse * 2.0f;
    (void)dc;
    if (!g_gfx || alpha <= 0.01f) return;
    for (i = 3; i >= 1; i--) {
        GraphicsPath gp;
        Pen pen(gfx_rgba(110, 236, 255, (int)((44 - i * 9) * alpha)), 2.5f + i * 1.5f);
        pen.SetLineJoin(LineJoinRound);
        gfx_make_round_rect(&gp, (float)x1 - grow - i * 1.5f, (float)y1 - grow - i * 1.5f,
                            (float)(x2 - x1) + (grow + i * 1.5f) * 2.0f,
                            (float)(y2 - y1) + (grow + i * 1.5f) * 2.0f, 12.0f);
        g_gfx->DrawPath(&pen, &gp);
    }
    gfx_make_round_rect(&p, (float)x1 + 1.5f, (float)y1 + 1.5f,
                        (float)(x2 - x1) - 3.0f, (float)(y2 - y1) - 3.0f, 10.0f);
    {
        Pen pen(gfx_rgba(170, 248, 255, (int)(240 * alpha)), 2.6f);
        pen.SetLineJoin(LineJoinRound);
        g_gfx->DrawPath(&pen, &p);
    }
}

/* ---------------- 星星 / 光芒 / 漂浮装饰 ---------------- */

void gfx_draw_star(HDC dc, float cx, float cy, float r,
                   int filled, float rotation, float alpha, float glow)
{
    PointF pts[10];
    int i;
    (void)dc;
    if (!g_gfx || alpha <= 0.01f) return;
    for (i = 0; i < 10; i++) {
        double ang = -GFX_PI / 2.0 + rotation + i * GFX_PI / 5.0;
        double rr = (i % 2 == 0) ? r : r * 0.43;
        pts[i] = PointF((REAL)(cx + cos(ang) * rr), (REAL)(cy + sin(ang) * rr));
    }
    if (filled && glow > 0.01f) {
        int k;
        for (k = 3; k >= 1; k--) {
            PointF gp[10];
            int j;
            for (j = 0; j < 10; j++) {
                gp[j] = PointF(cx + (pts[j].X - cx) * (1.0f + k * 0.16f),
                               cy + (pts[j].Y - cy) * (1.0f + k * 0.16f));
            }
            SolidBrush gb(gfx_rgba(255, 214, 90, (int)((22 - k * 4) * alpha * glow)));
            g_gfx->FillPolygon(&gb, gp, 10);
        }
    }
    if (filled) {
        PointF inner[10];
        Color cols[2] = {
            gfx_rgba(255, 248, 200, (int)(255 * alpha)),
            gfx_rgba(226, 150, 30, (int)(255 * alpha))
        };
        SolidBrush shadow(gfx_rgba(60, 34, 8, (int)(120 * alpha)));
        for (i = 0; i < 10; i++) inner[i] = PointF(pts[i].X + 1.0f, pts[i].Y + 1.8f);
        g_gfx->FillPolygon(&shadow, inner, 10);
        {
            LinearGradientBrush lg(PointF(cx, cy - r), PointF(cx, cy + r), cols[0], cols[1]);
            g_gfx->FillPolygon(&lg, pts, 10);
        }
        {
            Pen pen(gfx_rgba(120, 76, 16, (int)(230 * alpha)), 1.6f);
            pen.SetLineJoin(LineJoinRound);
            g_gfx->DrawPolygon(&pen, pts, 10);
        }
        {
            /* 左上高光 */
            PointF hl[6] = {
                PointF(cx, cy - r * 0.78f), PointF(cx + r * 0.20f, cy - r * 0.18f),
                PointF(cx + r * 0.05f, cy - r * 0.05f), PointF(cx - r * 0.25f, cy - r * 0.15f),
                PointF(cx - r * 0.10f, cy - r * 0.42f), PointF(cx, cy - r * 0.55f)
            };
            SolidBrush hb(gfx_rgba(255, 255, 245, (int)(130 * alpha)));
            g_gfx->FillPolygon(&hb, hl, 6);
        }
    } else {
        SolidBrush fill(gfx_rgba(52, 58, 84, (int)(220 * alpha)));
        g_gfx->FillPolygon(&fill, pts, 10);
        Pen pen(gfx_rgba(26, 30, 48, (int)(230 * alpha)), 1.6f);
        pen.SetLineJoin(LineJoinRound);
        g_gfx->DrawPolygon(&pen, pts, 10);
    }
}

void gfx_draw_rays(HDC dc, float cx, float cy, float r,
                   float alpha, float rotation)
{
    int i;
    (void)dc;
    if (!g_gfx || alpha <= 0.01f) return;
    for (i = 0; i < 16; i++) {
        double a0 = rotation + i * (2.0 * GFX_PI / 16.0);
        double half = (i % 2 == 0) ? 0.055 : 0.03;
        float len = (i % 2 == 0) ? r : r * 0.72f;
        PointF pts[3] = {
            PointF(cx, cy),
            PointF((REAL)(cx + cos(a0 - half) * len), (REAL)(cy + sin(a0 - half) * len)),
            PointF((REAL)(cx + cos(a0 + half) * len), (REAL)(cy + sin(a0 + half) * len))
        };
        LinearGradientBrush lg(PointF(cx, cy),
                               PointF((REAL)(cx + cos(a0) * len), (REAL)(cy + sin(a0) * len)),
                               gfx_rgba(255, 236, 160, (int)(alpha * 165)),
                               gfx_rgba(255, 210, 110, 0));
        g_gfx->FillPolygon(&lg, pts, 3);
    }
}

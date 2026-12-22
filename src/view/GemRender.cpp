/* src/view/GemRender.cpp —— 5 种立体多切面宝石（启动时预渲染 128×128 ARGB 贴图缓存）
 * 与特殊宝石标记独立叠加层（行/列胶囊箭头、炸弹星徽、彩虹能量环）。
 * 形状编码：红圆、绿三角、黄方、紫菱、蓝六边形（三角形与正方形颜色已互换）。
 */
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include "GfxUtils.h"
#include "GfxInternal.h"
#include "GemRender.h"

#include <math.h>
#include <vector>

using namespace Gdiplus;

#define SPRITE_SIZE 128

static Bitmap* g_sprites[5] = { NULL, NULL, NULL, NULL, NULL };

/* ---------------- 形状路径 ---------------- */

static void add_rounded_polygon(GraphicsPath& path, const PointF* pts, int n, float radius)
{
    std::vector<PointF> poly;
    int i, k;
    for (i = 0; i < n; i++) {
        PointF prev = pts[(i + n - 1) % n];
        PointF cur = pts[i];
        PointF next = pts[(i + 1) % n];
        float vx1 = prev.X - cur.X, vy1 = prev.Y - cur.Y;
        float vx2 = next.X - cur.X, vy2 = next.Y - cur.Y;
        float l1 = (float)sqrt(vx1 * vx1 + vy1 * vy1);
        float l2 = (float)sqrt(vx2 * vx2 + vy2 * vy2);
        float d = radius;
        PointF pIn, pOut;
        if (l1 < 0.001f || l2 < 0.001f) continue;
        if (d > l1 * 0.5f) d = l1 * 0.5f;
        if (d > l2 * 0.5f) d = l2 * 0.5f;
        pIn = PointF(cur.X + vx1 / l1 * d, cur.Y + vy1 / l1 * d);
        pOut = PointF(cur.X + vx2 / l2 * d, cur.Y + vy2 / l2 * d);
        /* 二次贝塞尔近似圆角：pIn -> cur -> pOut */
        for (k = 0; k <= 6; k++) {
            float t = (float)k / 6.0f;
            float u = 1.0f - t;
            float qx = u * u * pIn.X + 2 * u * t * cur.X + t * t * pOut.X;
            float qy = u * u * pIn.Y + 2 * u * t * cur.Y + t * t * pOut.Y;
            poly.push_back(PointF(qx, qy));
        }
    }
    if (!poly.empty()) {
        path.AddPolygon(&poly[0], (INT)poly.size());
    }
}

/* 颜色 -> 形状编号（0 圆 / 1 方 / 2 三角 / 3 菱 / 4 六边形）：绿=三角、黄=方 */
static int shape_for_color(int color)
{
    if (color == 1) return 2;   /* 绿色 -> 三角形 */
    if (color == 2) return 1;   /* 黄色 -> 正方形 */
    return color;
}

static void build_gem_path(GraphicsPath& path, int shape)
{
    const float cx = 64.0f, cy = 64.0f;
    path.Reset();
    switch (shape) {
    case 0: /* 红：圆 */
        path.AddEllipse(18.0f, 18.0f, 92.0f, 92.0f);
        break;
    case 1: { /* 黄：圆角方形 */
        gfx_make_round_rect(&path, 20.0f, 20.0f, 88.0f, 88.0f, 17.0f);
        break;
    }
    case 2: { /* 绿：圆角三角形 */
        PointF pts[3] = { PointF(64.0f, 12.0f), PointF(114.0f, 106.0f), PointF(14.0f, 106.0f) };
        add_rounded_polygon(path, pts, 3, 14.0f);
        break;
    }
    case 3: { /* 紫：圆角菱形 */
        PointF pts[4] = { PointF(64.0f, 8.0f), PointF(114.0f, 64.0f),
                          PointF(64.0f, 120.0f), PointF(14.0f, 64.0f) };
        add_rounded_polygon(path, pts, 4, 11.0f);
        break;
    }
    default: { /* 蓝：尖角朝上圆角六边形 */
        PointF pts[6];
        int i;
        for (i = 0; i < 6; i++) {
            double ang = -GFX_PI / 2.0 + i * GFX_PI / 3.0;
            pts[i] = PointF((REAL)(cx + cos(ang) * 47.0), (REAL)(cy + sin(ang) * 47.0));
        }
        add_rounded_polygon(path, pts, 6, 10.0f);
        break;
    }
    }
}

/* 4 角星芒 */
static void fill_sparkle(Graphics& g, float cx, float cy, float r, const Color& col)
{
    PointF pts[8];
    int i;
    for (i = 0; i < 8; i++) {
        double ang = -GFX_PI / 2.0 + i * GFX_PI / 4.0;
        double rr = (i % 2 == 0) ? r : r * 0.28;
        pts[i] = PointF((REAL)(cx + cos(ang) * rr), (REAL)(cy + sin(ang) * rr));
    }
    SolidBrush br(col);
    g.FillPolygon(&br, pts, 8);
}

static void fill_poly(Graphics& g, const PointF* pts, int n, const Color& col)
{
    SolidBrush br(col);
    g.FillPolygon(&br, pts, n);
}

static Color mul_alpha(Color c, int a)
{
    int v = (int)((int)c.GetA() * a + 127) / 255;
    if (v > 255) v = 255;
    return Color((BYTE)v, c.GetR(), c.GetG(), c.GetB());
}

static void fill_poly_grad(Graphics& g, const PointF* pts, int n,
                           PointF a, PointF b, const Color& c1, const Color& c2)
{
    LinearGradientBrush lg(a, b, c1, c2);
    g.FillPolygon(&lg, pts, n);
}

/* ---------------- 单颗宝石预渲染 ---------------- */

static void render_gem_sprite(int color)
{
    const GemPalette* pal = gfx_gem_palette(color);
    Bitmap* bmp = new Bitmap(SPRITE_SIZE, SPRITE_SIZE, PixelFormat32bppPARGB);
    Graphics g(bmp);
    GraphicsPath path;
    int i;

    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g.SetCompositingQuality(CompositingQualityHighQuality);
    g.SetCompositingMode(CompositingModeSourceOver);

    {
        int shape = shape_for_color(color);
        build_gem_path(path, shape);
    }

    /* 1. 棋盘落影：多层椭圆柔和阴影 */
    for (i = 0; i < 5; i++) {
        SolidBrush sb(Color(20, 2, 4, 14));
        float grow = i * 1.4f;
        g.FillEllipse(&sb, 20.0f - grow, 70.0f - grow * 0.4f,
                      88.0f + grow * 2.0f, 42.0f + grow * 0.8f);
    }

    /* 2. 外轮廓主体渐变（左上亮 -> 右下暗） */
    {
        LinearGradientBrush lg(PointF(30.0f, 24.0f), PointF(98.0f, 108.0f),
                               pal->fillTop, pal->fillBottom);
        g.FillPath(&lg, &path);
    }

    /* 3. 切面明暗块（裁剪在轮廓内） */
    {
        GraphicsState st = g.Save();
        g.SetClip(&path);
        switch (shape_for_color(color)) {
        case 0: { /* 圆 */
            PointF lightFacet[6] = { PointF(22.0f, 62.0f), PointF(32.0f, 36.0f), PointF(58.0f, 20.0f),
                                     PointF(84.0f, 25.0f), PointF(54.0f, 42.0f), PointF(40.0f, 68.0f) };
            PointF darkFacet[6] = { PointF(106.0f, 70.0f), PointF(98.0f, 98.0f), PointF(72.0f, 112.0f),
                                    PointF(48.0f, 108.0f), PointF(78.0f, 88.0f), PointF(90.0f, 64.0f) };
            PointF rightFacet[4] = { PointF(88.0f, 30.0f), PointF(108.0f, 50.0f),
                                     PointF(106.0f, 78.0f), PointF(84.0f, 58.0f) };
            fill_poly(g, lightFacet, 6, Color(56, 255, 255, 255));
            fill_poly(g, rightFacet, 4, Color(24, 255, 255, 255));
            fill_poly(g, darkFacet, 6, Color(58, 0, 10, 30));
            break;
        }
        case 1: { /* 方 */
            PointF f1[4] = { PointF(20.0f, 20.0f), PointF(74.0f, 20.0f), PointF(20.0f, 74.0f), PointF(20.0f, 20.0f) };
            PointF f2[5] = { PointF(74.0f, 20.0f), PointF(108.0f, 20.0f), PointF(108.0f, 48.0f), PointF(88.0f, 62.0f), PointF(58.0f, 48.0f) };
            PointF f3[4] = { PointF(108.0f, 108.0f), PointF(56.0f, 108.0f), PointF(108.0f, 56.0f), PointF(108.0f, 108.0f) };
            PointF f4[4] = { PointF(20.0f, 108.0f), PointF(20.0f, 86.0f), PointF(42.0f, 108.0f), PointF(20.0f, 108.0f) };
            fill_poly(g, f1, 3, Color(50, 255, 255, 255));
            fill_poly(g, f2, 5, Color(24, 255, 255, 255));
            fill_poly(g, f3, 3, Color(58, 0, 10, 30));
            fill_poly(g, f4, 3, Color(34, 0, 10, 30));
            /* 棱线 */
            {
                Pen ridge(Color(70, 255, 255, 255), 1.4f);
                g.DrawLine(&ridge, 24.0f, 24.0f, 104.0f, 104.0f);
                Pen ridge2(Color(60, 0, 10, 30), 1.2f);
                g.DrawLine(&ridge2, 104.0f, 24.0f, 24.0f, 104.0f);
            }
            break;
        }
        case 2: { /* 三角：明显中脊切面 */
            PointF leftFacet[4] = { PointF(64.0f, 14.0f), PointF(14.0f, 106.0f),
                                    PointF(64.0f, 100.0f), PointF(64.0f, 14.0f) };
            PointF rightFacet[4] = { PointF(64.0f, 14.0f), PointF(114.0f, 106.0f),
                                     PointF(64.0f, 100.0f), PointF(64.0f, 14.0f) };
            PointF baseStrip[4] = { PointF(22.0f, 104.0f), PointF(106.0f, 104.0f),
                                    PointF(112.0f, 112.0f), PointF(16.0f, 112.0f) };
            PointF upperHi[4] = { PointF(64.0f, 16.0f), PointF(44.0f, 54.0f),
                                  PointF(64.0f, 46.0f), PointF(64.0f, 16.0f) };
            fill_poly(g, leftFacet, 3, Color(40, 255, 255, 255));
            fill_poly(g, rightFacet, 3, Color(46, 0, 10, 30));
            fill_poly(g, upperHi, 3, Color(38, 255, 255, 255));
            fill_poly(g, baseStrip, 4, Color(70, pal->highlight.GetR(), pal->highlight.GetG(), pal->highlight.GetB()));
            {
                Pen ridgeL(Color(120, 255, 255, 255), 1.8f);
                g.DrawLine(&ridgeL, 64.0f, 16.0f, 64.0f, 100.0f);
                Pen ridgeD(Color(90, 0, 10, 30), 1.4f);
                g.DrawLine(&ridgeD, 66.0f, 18.0f, 66.0f, 100.0f);
                Pen cross(Color(64, 255, 255, 255), 1.4f);
                g.DrawLine(&cross, 34.0f, 78.0f, 94.0f, 78.0f);
            }
            break;
        }
        case 3: { /* 菱形：四切面 + 十字棱线 */
            PointF topLeft[4] = { PointF(64.0f, 8.0f), PointF(64.0f, 64.0f), PointF(14.0f, 64.0f), PointF(64.0f, 8.0f) };
            PointF topRight[4] = { PointF(64.0f, 8.0f), PointF(114.0f, 64.0f), PointF(64.0f, 64.0f), PointF(64.0f, 8.0f) };
            PointF botLeft[4] = { PointF(14.0f, 64.0f), PointF(64.0f, 64.0f), PointF(64.0f, 120.0f), PointF(14.0f, 64.0f) };
            PointF botRight[4] = { PointF(114.0f, 64.0f), PointF(64.0f, 120.0f), PointF(64.0f, 64.0f), PointF(114.0f, 64.0f) };
            PointF innerHi[6] = { PointF(64.0f, 20.0f), PointF(92.0f, 52.0f), PointF(66.0f, 46.0f),
                                  PointF(54.0f, 62.0f), PointF(38.0f, 54.0f), PointF(56.0f, 34.0f) };
            fill_poly(g, topLeft, 3, Color(48, 255, 255, 255));
            fill_poly(g, topRight, 3, Color(20, 255, 255, 255));
            fill_poly(g, botLeft, 3, Color(26, 0, 10, 30));
            fill_poly(g, botRight, 3, Color(56, 0, 10, 30));
            fill_poly(g, innerHi, 6, Color(40, 255, 255, 255));
            {
                Pen ridge(Color(135, 255, 255, 255), 1.8f);
                g.DrawLine(&ridge, 64.0f, 12.0f, 64.0f, 116.0f);
                Pen ridge2(Color(110, pal->highlight.GetR(), pal->highlight.GetG(), pal->highlight.GetB()), 1.5f);
                g.DrawLine(&ridge2, 18.0f, 64.0f, 110.0f, 64.0f);
            }
            break;
        }
        default: { /* 六边形：六切面 */
            PointF v[6];
            float midX = 64.0f, midY = 64.0f;
            int k;
            for (k = 0; k < 6; k++) {
                double ang = -GFX_PI / 2.0 + k * GFX_PI / 3.0;
                v[k] = PointF((REAL)(midX + cos(ang) * 47.0), (REAL)(midY + sin(ang) * 47.0));
            }
            static const int shade[6] = { 30, 42, 16, -16, -42, -24 };
            for (k = 0; k < 6; k++) {
                PointF tri[3] = { PointF(64.0f, 64.0f), v[k], v[(k + 1) % 6] };
                int s = shade[k];
                Color c = (s >= 0) ? Color((BYTE)s, 255, 255, 255) : Color((BYTE)(-s), 0, 10, 30);
                fill_poly(g, tri, 3, c);
            }
            {
                Pen ridge(Color(95, 255, 255, 255), 1.4f);
                for (k = 0; k < 6; k++) {
                    g.DrawLine(&ridge, 64.0f, 64.0f, v[k].X, v[k].Y);
                }
            }
            break;
        }
        }

        /* 4. 右下内反光：底部边缘内侧高光 */
        {
            SolidBrush bottomRefl(Color(52, pal->highlight.GetR(), pal->highlight.GetG(), pal->highlight.GetB()));
            g.FillEllipse(&bottomRefl, 34.0f, 86.0f, 60.0f, 30.0f);
            SolidBrush bottomRefl2(Color(58, 255, 255, 255));
            g.FillEllipse(&bottomRefl2, 46.0f, 96.0f, 36.0f, 14.0f);
        }

        /* 5. 左上大镜面高光（椭圆 sheen + 高光点） */
        {
            SolidBrush sheen(Color(64, 255, 255, 255));
            g.FillEllipse(&sheen, 28.0f, 26.0f, 40.0f, 22.0f);
            SolidBrush sheen2(Color(120, 255, 255, 255));
            g.FillEllipse(&sheen2, 34.0f, 30.0f, 20.0f, 10.0f);
            SolidBrush spec(Color(225, pal->highlight.GetR(), pal->highlight.GetG(), pal->highlight.GetB()));
            g.FillEllipse(&spec, 36.0f, 30.0f, 11.0f, 6.5f);
            SolidBrush spec2(Color(240, 255, 255, 255));
            g.FillEllipse(&spec2, 39.0f, 31.5f, 5.0f, 3.0f);
        }
        g.Restore(st);
    }

    /* 6. 底部边缘光：沿轮廓内侧的底部亮边 */
    {
        GraphicsState st = g.Save();
        g.SetClip(&path);
        LinearGradientBrush rimBrush(PointF(0.0f, 24.0f), PointF(0.0f, 114.0f),
                                     Color(0, pal->highlight.GetR(), pal->highlight.GetG(), pal->highlight.GetB()),
                                     Color(150, pal->highlight.GetR(), pal->highlight.GetG(), pal->highlight.GetB()));
        Pen rimPen(&rimBrush, 5.5f);
        g.DrawPath(&rimPen, &path);
        /* 左上内缘亮线 */
        LinearGradientBrush topBrush(PointF(0.0f, 10.0f), PointF(0.0f, 84.0f),
                                     Color(130, 255, 255, 255), Color(0, 255, 255, 255));
        Pen topPen(&topBrush, 2.4f);
        g.DrawPath(&topPen, &path);
        g.Restore(st);
    }

    /* 7. 2px 深色半透明描边（贴图 2 倍尺寸，4px ≈ 显示 2px） */
    {
        Pen outline(pal->outline, 4.0f);
        outline.SetLineJoin(LineJoinRound);
        g.DrawPath(&outline, &path);
    }

    /* 8. 顶部小星芒 */
    fill_sparkle(g, 38.0f, 30.0f, 9.0f, Color(210, 255, 255, 255));
    fill_sparkle(g, 38.0f, 30.0f, 4.5f, Color(255, 255, 255, 255));
    fill_sparkle(g, 92.0f, 48.0f, 4.0f, Color(110, 255, 255, 255));

    g_sprites[color] = bmp;
}

void gem_render_init(void)
{
    int i;
    for (i = 0; i < 5; i++) {
        if (!g_sprites[i]) render_gem_sprite(i);
    }
}

void gem_render_shutdown(void)
{
    int i;
    for (i = 0; i < 5; i++) {
        if (g_sprites[i]) {
            delete g_sprites[i];
            g_sprites[i] = NULL;
        }
    }
}

/* ---------------- 特殊标记叠加层 ---------------- */

/* 行/列箭头配色：与对应宝石同色系，但更鲜艳明亮（按 GemColor 下标 0~4） */
static const int kArrowMain[5][3] = {
    { 255,  90, 128 },   /* 红 */
    {  54, 255, 176 },   /* 绿 */
    { 255, 220,  84 },   /* 黄 */
    { 206, 152, 255 },   /* 紫 */
    { 104, 226, 255 }    /* 蓝 */
};
static const int kArrowHigh[5][3] = {
    { 255, 214, 228 },
    { 206, 255, 238 },
    { 255, 250, 208 },
    { 244, 230, 255 },
    { 218, 248, 255 }
};
static const int kArrowLow[5][3] = {
    { 198,  16,  62 },
    {   4, 156, 100 },
    { 212, 128,   0 },
    { 116,  56, 218 },
    {  28, 140, 232 }
};

static void draw_line_marker(Graphics& g, float cx, float cy, float cell, bool horizontal,
                             int color, float alpha)
{
    float cw = cell * 0.66f;
    float ch = cell * 0.29f;
    float w = horizontal ? cw : ch;
    float h = horizontal ? ch : cw;
    float x = cx - w * 0.5f, y = cy - h * 0.5f;
    Color mainCol, hiCol, loCol;
    GraphicsPath cap;
    if (color < 0 || color > 4) color = 0;
    mainCol = Color(255, kArrowMain[color][0], kArrowMain[color][1], kArrowMain[color][2]);
    hiCol = Color(255, kArrowHigh[color][0], kArrowHigh[color][1], kArrowHigh[color][2]);
    loCol = Color(255, kArrowLow[color][0], kArrowLow[color][1], kArrowLow[color][2]);

    /* 外发光 */
    {
        int i;
        for (i = 1; i <= 3; i++) {
            GraphicsPath gp;
            Pen pen(Color((BYTE)((64 - i * 14) * alpha), mainCol.GetR(), mainCol.GetG(), mainCol.GetB()), 2.0f + i * 1.4f);
            gfx_make_round_rect(&gp, x - i * 1.2f, y - i * 1.2f, w + i * 2.4f, h + i * 2.4f, h * 0.5f + i);
            g.DrawPath(&pen, &gp);
        }
    }
    /* 深色半透明胶囊底 */
    gfx_make_round_rect(&cap, x, y, w, h, h * 0.5f);
    {
        SolidBrush cb(Color((BYTE)(192 * alpha), 8, 12, 28));
        g.FillPath(&cb, &cap);
    }
    {
        LinearGradientBrush gloss(PointF(x, y), PointF(x, y + h),
                                  Color((BYTE)(52 * alpha), 255, 255, 255),
                                  Color(0, 255, 255, 255));
        g.FillPath(&gloss, &cap);
    }
    {
        Pen border(Color((BYTE)(212 * alpha), mainCol.GetR(), mainCol.GetG(), mainCol.GetB()), 1.3f);
        g.DrawPath(&border, &cap);
    }

    /* 双向箭头多边形：横/竖共用同一套长轴尺寸，仅方向不同 */
    {
        float L = (horizontal ? cx : cy) - cw * 0.42f;
        float R = (horizontal ? cx : cy) + cw * 0.42f;
        float tip = cw * 0.16f;
        float hw = ch * 0.37f;
        float sw = ch * 0.15f;
        PointF pts[10];
        if (horizontal) {
            pts[0] = PointF(L, cy);
            pts[1] = PointF(L + tip, cy - hw);
            pts[2] = PointF(L + tip, cy - sw);
            pts[3] = PointF(R - tip, cy - sw);
            pts[4] = PointF(R - tip, cy - hw);
            pts[5] = PointF(R, cy);
            pts[6] = PointF(R - tip, cy + hw);
            pts[7] = PointF(R - tip, cy + sw);
            pts[8] = PointF(L + tip, cy + sw);
            pts[9] = PointF(L + tip, cy + hw);
        } else {
            pts[0] = PointF(cx, L);
            pts[1] = PointF(cx - hw, L + tip);
            pts[2] = PointF(cx - sw, L + tip);
            pts[3] = PointF(cx - sw, R - tip);
            pts[4] = PointF(cx - hw, R - tip);
            pts[5] = PointF(cx, R);
            pts[6] = PointF(cx + hw, R - tip);
            pts[7] = PointF(cx + sw, R - tip);
            pts[8] = PointF(cx + sw, L + tip);
            pts[9] = PointF(cx + hw, L + tip);
        }
        /* 箭头外发光 */
        {
            PointF glowPts[10];
            int i;
            for (i = 0; i < 10; i++) {
                glowPts[i] = PointF(cx + (pts[i].X - cx) * 1.14f, cy + (pts[i].Y - cy) * 1.14f);
            }
            SolidBrush gb(Color((BYTE)(70 * alpha), mainCol.GetR(), mainCol.GetG(), mainCol.GetB()));
            g.FillPolygon(&gb, glowPts, 10);
        }
        {
            PointF a = horizontal ? PointF(cx, y) : PointF(x, cy);
            PointF b = horizontal ? PointF(cx, y + h) : PointF(x + w, cy);
            LinearGradientBrush lg(a, b, mul_alpha(hiCol, (int)(255 * alpha)), mul_alpha(loCol, (int)(255 * alpha)));
            g.FillPolygon(&lg, pts, 10);
        }
        {
            Pen outline(Color((BYTE)(220 * alpha), 16, 20, 40), 1.6f);
            outline.SetLineJoin(LineJoinRound);
            g.DrawPolygon(&outline, pts, 10);
        }
        {
            /* 轴高光 */
            Pen hl(Color((BYTE)(190 * alpha), 255, 255, 255), 1.1f);
            if (horizontal) {
                g.DrawLine(&hl, L + tip + 1.0f, cy - sw * 0.45f, R - tip - 1.0f, cy - sw * 0.45f);
            } else {
                g.DrawLine(&hl, cx - sw * 0.45f, L + tip + 1.0f, cx - sw * 0.45f, R - tip - 1.0f);
            }
            SolidBrush dot(Color((BYTE)(210 * alpha), 255, 255, 255));
            g.FillEllipse(&dot, cx - 1.2f, cy - 1.2f, 2.4f, 2.4f);
        }
    }
}

static void draw_bomb_marker(Graphics& g, float cx, float cy, float cell, float alpha, double time_ms)
{
    float pulse = 0.86f + 0.14f * (float)(0.5 + 0.5 * sin(time_ms * 0.006));
    float R = cell * 0.205f;
    int i;

    /* 径向光晕 */
    for (i = 6; i >= 1; i--) {
        float rr = R * (1.05f + i * 0.22f);
        SolidBrush gb(Color((BYTE)((16 * pulse) * alpha), 255, 214, 90));
        g.FillEllipse(&gb, cx - rr, cy - rr, rr * 2.0f, rr * 2.0f);
    }

    /* 星徽 */
    {
        PointF pts[10];
        PointF hlPts[10];
        for (i = 0; i < 10; i++) {
            double ang = -GFX_PI / 2.0 + i * GFX_PI / 5.0;
            double rr = (i % 2 == 0) ? R : R * 0.44;
            pts[i] = PointF((REAL)(cx + cos(ang) * rr), (REAL)(cy + sin(ang) * rr));
            hlPts[i] = PointF(pts[i].X + 0.9f, pts[i].Y + 1.4f);
        }
        {
            SolidBrush shadow(Color((BYTE)(130 * alpha), 40, 20, 0));
            g.FillPolygon(&shadow, hlPts, 10);
        }
        {
            LinearGradientBrush lg(PointF(cx - R, cy - R), PointF(cx + R, cy + R),
                                   Color((BYTE)(255 * alpha), 255, 246, 190),
                                   Color((BYTE)(255 * alpha), 210, 132, 18));
            g.FillPolygon(&lg, pts, 10);
        }
        {
            Pen outline(Color((BYTE)(235 * alpha), 78, 44, 8), 1.5f);
            outline.SetLineJoin(LineJoinRound);
            g.DrawPolygon(&outline, pts, 10);
        }
        {
            /* 左上高光切面 */
            PointF hi[6] = {
                PointF(cx, cy - R * 0.82f), PointF(cx + R * 0.22f, cy - R * 0.20f),
                PointF(cx + R * 0.05f, cy - R * 0.04f), PointF(cx - R * 0.28f, cy - R * 0.16f),
                PointF(cx - R * 0.12f, cy - R * 0.46f), PointF(cx, cy - R * 0.58f)
            };
            SolidBrush hb(Color((BYTE)(130 * alpha), 255, 255, 245));
            g.FillPolygon(&hb, hi, 6);
        }
        {
            SolidBrush core(Color((BYTE)(185 * alpha), 255, 252, 230));
            g.FillEllipse(&core, cx - R * 0.18f, cy - R * 0.18f, R * 0.36f, R * 0.36f);
            SolidBrush core2(Color((BYTE)(240 * alpha), 255, 255, 255));
            g.FillEllipse(&core2, cx - R * 0.09f, cy - R * 0.09f, R * 0.18f, R * 0.18f);
        }
    }
}

static void draw_rainbow_marker(Graphics& g, float cx, float cy, float cell, float alpha, double time_ms)
{
    static const int cols[6][3] = {
        { 255, 90, 90 }, { 255, 170, 60 }, { 255, 228, 80 },
        { 80, 220, 110 }, { 80, 160, 255 }, { 190, 115, 255 }
    };
    float R = cell * 0.285f;
    float penW = cell * 0.080f;
    float rot = (float)(time_ms * 0.0014);
    float pulse = 0.75f + 0.25f * (float)(0.5 + 0.5 * sin(time_ms * 0.005));
    int i;

    /* 脉动光晕环 */
    {
        int k;
        for (k = 3; k >= 1; k--) {
            Pen hp(Color((BYTE)((24 + 8 * k) * pulse * alpha), 180, 150, 255), penW * (1.4f + k * 0.55f));
            g.DrawEllipse(&hp, cx - R - k * 0.8f, cy - R - k * 0.8f, (R + k * 0.8f) * 2.0f, (R + k * 0.8f) * 2.0f);
        }
    }

    /* 六段彩色能量弧 */
    for (i = 0; i < 6; i++) {
        float start = rot + i * 60.0f;
        GraphicsPath arc;
        RectF rr(cx - R, cy - R, R * 2.0f, R * 2.0f);
        Color c((BYTE)(255 * alpha), (BYTE)cols[i][0], (BYTE)cols[i][1], (BYTE)cols[i][2]);
        arc.AddArc(rr, start + 3.0f, 54.0f);
        {
            Pen glow(Color((BYTE)(78 * alpha), c.GetR(), c.GetG(), c.GetB()), penW * 2.0f);
            glow.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            g.DrawPath(&glow, &arc);
        }
        {
            Pen pen(c, penW);
            pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            g.DrawPath(&pen, &arc);
        }
        {
            /* 内高光细弧 */
            Pen hi(Color((BYTE)(120 * alpha), 255, 255, 255), penW * 0.32f);
            hi.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            GraphicsPath arc2;
            arc2.AddArc(RectF(cx - R * 0.88f, cy - R * 0.88f, R * 1.76f, R * 1.76f), start + 10.0f, 40.0f);
            g.DrawPath(&hi, &arc2);
        }
    }

    /* 白色镜面高光点 */
    {
        double a1 = rot - 2.2;
        float x1 = (float)(cx + cos(a1) * R), y1 = (float)(cy + sin(a1) * R);
        SolidBrush s1(Color((BYTE)(230 * alpha), 255, 255, 255));
        g.FillEllipse(&s1, x1 - penW * 0.38f, y1 - penW * 0.38f, penW * 0.76f, penW * 0.76f);
        double a2 = rot + 0.6;
        float x2 = (float)(cx + cos(a2) * R), y2 = (float)(cy + sin(a2) * R);
        SolidBrush s2(Color((BYTE)(150 * alpha), 255, 255, 255));
        g.FillEllipse(&s2, x2 - penW * 0.24f, y2 - penW * 0.24f, penW * 0.48f, penW * 0.48f);
    }

    /* 中心微光 */
    {
        SolidBrush center(Color((BYTE)(50 * alpha), 255, 255, 255));
        g.FillEllipse(&center, cx - R * 0.30f, cy - R * 0.30f, R * 0.60f, R * 0.60f);
    }
}

/* ---------------- 对外宝石绘制 ---------------- */

void gem_draw(HDC dc, float cx, float cy, float cell, float scale,
              int color, int special, float alpha, double time_ms)
{
    Graphics* g = gfx_graphics();
    float destW;
    (void)dc;
    if (!g) return;
    if (color < 0 || color > 4) return;
    if (alpha <= 0.015f) return;
    if (!g_sprites[color]) gem_render_init();
    if (!g_sprites[color]) return;
    if (scale <= 0.01f) scale = 0.01f;

    destW = cell * scale;
    {
        RectF dest(cx - destW * 0.5f, cy - destW * 0.5f, destW, destW);
        if (alpha >= 0.995f) {
            g->DrawImage(g_sprites[color], dest);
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
            g->DrawImage(g_sprites[color], dest, 0.0f, 0.0f,
                         (float)SPRITE_SIZE, (float)SPRITE_SIZE, UnitPixel, &ia);
        }
    }

    switch (special) {
    case 1: /* LINE_H */
        draw_line_marker(*g, cx, cy, cell * scale, true, color, alpha);
        break;
    case 2: /* LINE_V */
        draw_line_marker(*g, cx, cy, cell * scale, false, color, alpha);
        break;
    case 3: /* BOMB */
        draw_bomb_marker(*g, cx, cy, cell * scale, alpha, time_ms);
        break;
    case 4: /* RAINBOW */
        draw_rainbow_marker(*g, cx, cy, cell * scale, alpha, time_ms);
        break;
    default:
        break;
    }
}

/* GfxUtils.h 中声明的装饰宝石（菜单/结算的漂浮剪影） */
void gfx_draw_gem_deco(HDC dc, float cx, float cy, float cell_size,
                       int color, float alpha, float rot_deg)
{
    Graphics* g = gfx_graphics();
    (void)dc;
    if (!g || color < 0 || color > 4 || alpha <= 0.01f) return;
    if (!g_sprites[color]) gem_render_init();
    if (!g_sprites[color]) return;
    {
        GraphicsState st = g->Save();
        g->TranslateTransform(cx, cy);
        g->RotateTransform(rot_deg);
        {
            ImageAttributes ia;
            ColorMatrix cm = {
                1, 0, 0, 0, 0,
                0, 1, 0, 0, 0,
                0, 0, 1, 0, 0,
                0, 0, 0, alpha, 0,
                0, 0, 0, 0, 1
            };
            ia.SetColorMatrix(&cm);
            g->DrawImage(g_sprites[color],
                         RectF(-cell_size * 0.5f, -cell_size * 0.5f, cell_size, cell_size),
                         0.0f, 0.0f, (float)SPRITE_SIZE, (float)SPRITE_SIZE,
                         UnitPixel, &ia);
        }
        g->Restore(st);
    }
}

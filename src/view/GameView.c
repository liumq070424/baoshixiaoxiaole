/* src/view/GameView.c —— 成员C：图形界面（纯 Win32 GDI + 双缓冲）
 *
 * 负责：窗口与帧循环（A-C1、B-C5）、棋盘与宝石/特殊标记渲染（A-C2、B-C1）、
 *       鼠标点击接入控制器（B-C2）、按 TurnReport 播放动画（B-C3）、
 *       HUD / 三个按钮 / 提示高亮 / 结算遮罩（B-C4）。
 *
 * 约定：View 不计算任何消除规则；只读 controller_board()、controller_hud()、
 *       controller_last_report()，动画播完调用一次 controller_finish_animation()。
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <windowsx.h>

#include "GameView.h"
#include "GfxUtils.h"
#include "GemRender.h"
#include "EffectMgr.h"
#include "gem/BoardModel.h"
#include "gem/GameController.h"
#include "gem/Types.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- 布局常量 ---------------- */

#define WIN_W       800
#define WIN_H       650

#define BOARD_X     24
#define BOARD_Y     110
#define CELL_SIZE   64
#define BOARD_PIX   (CELL_SIZE * BOARD_COLS)

#define PANEL_X     (BOARD_X + BOARD_PIX + 16)
#define PANEL_W     224

#define OVERLAY_W   400
#define OVERLAY_H   280
#define OVERLAY_X   ((WIN_W - OVERLAY_W) / 2)
#define OVERLAY_Y   ((WIN_H - OVERLAY_H) / 2)

/* 动画时长（毫秒） */
#define DUR_SWAP          180
#define DUR_CLEAR         780   /* 消除前闪烁时长：原 280ms 加长 0.5s */
#define DUR_FALL          340

/* 按钮/悬停编号 */
enum {
    BTN_NONE = 0,
    BTN_UNDO,
    BTN_HINT,
    BTN_RESTART,
    BTN_OVERLAY_BACK,
    BTN_OVERLAY_RESTART,
    BTN_OVERLAY_NEXT,
    BTN_MENU_START,
    BTN_MENU_RULES,
    BTN_MENU_EXIT,
    BTN_RULES_BACK,
    BTN_POPUP_START,
    BTN_SELECT_BACK,
    BTN_PAGE_PREV,
    BTN_PAGE_NEXT,
    BTN_BACK,
    BTN_LEVEL_BASE = 16     /* 关卡卡片：BTN_LEVEL_BASE + 关卡下标 */
};

/* 画面：主界面、规则说明、选关、对局 */
typedef enum {
    SCREEN_MENU = 0,
    SCREEN_LEVEL_SELECT,
    SCREEN_GAME,
    SCREEN_RULES
} ViewScreen;

static const RECT kBtnUndo    = { PANEL_X, 112, PANEL_X + PANEL_W, 170 };
static const RECT kBtnHint    = { PANEL_X, 182, PANEL_X + PANEL_W, 240 };
static const RECT kBtnRestart = { PANEL_X, 252, PANEL_X + PANEL_W, 310 };

/* 结算遮罩三个按钮：返回选关 / 再来一局 / 下一关卡 */
#define OV_BTN_W   118
#define OV_BTN_GAP 10
#define OV_BTN_X0  (OVERLAY_X + (OVERLAY_W - (3 * OV_BTN_W + 2 * OV_BTN_GAP)) / 2)
#define OV_BTN_Y   (OVERLAY_Y + 198)
static const RECT kOverlayBtnBack    = { OV_BTN_X0, OV_BTN_Y, OV_BTN_X0 + OV_BTN_W, OV_BTN_Y + 56 };
static const RECT kOverlayBtnRestart = { OV_BTN_X0 + OV_BTN_W + OV_BTN_GAP, OV_BTN_Y,
                                         OV_BTN_X0 + 2 * OV_BTN_W + OV_BTN_GAP, OV_BTN_Y + 56 };
static const RECT kOverlayBtnNext    = { OV_BTN_X0 + 2 * (OV_BTN_W + OV_BTN_GAP), OV_BTN_Y,
                                         OV_BTN_X0 + 3 * OV_BTN_W + 2 * OV_BTN_GAP, OV_BTN_Y + 56 };

/* 主界面按钮 */
static const RECT kBtnMenuStart = { 270, 296, 530, 352 };
static const RECT kBtnMenuRules = { 270, 368, 530, 424 };
static const RECT kBtnMenuExit  = { 270, 440, 530, 496 };

/* 规则说明界面返回按钮 */
static const RECT kBtnRulesBack = { 300, 574, 500, 630 };

/* 选关任务弹窗（居中） */
#define POPUP_W 460
#define POPUP_H 310
#define POPUP_X ((WIN_W - POPUP_W) / 2)
#define POPUP_Y ((WIN_H - POPUP_H) / 2)
static const RECT kBtnPopupStart = {
    POPUP_X + (POPUP_W - 200) / 2, POPUP_Y + 240,
    POPUP_X + (POPUP_W - 200) / 2 + 200, POPUP_Y + 294
};

/* 对局内“返回选关”按钮 */
static const RECT kBtnGameBack  = { PANEL_X, 586, PANEL_X + PANEL_W, 634 };

/* 选关界面：每页 2 行 × 3 列共 6 张卡片，左右各一个翻页按钮 */
#define SELECT_COLS        3
#define SELECT_ROWS        2
#define SELECT_PER_PAGE    (SELECT_COLS * SELECT_ROWS)
#define SELECT_AREA_LEFT   88
#define SELECT_AREA_RIGHT  712
#define SELECT_AREA_TOP    150
#define SELECT_AREA_BOTTOM 566
#define SELECT_CARD_GAP    16
static const RECT kBtnSelectBack = { 28, 584, 220, 632 };
static const RECT kBtnPagePrev   = { 18, 328, 62, 388 };
static const RECT kBtnPageNext   = { 738, 328, 782, 388 };

/* ---------------- A-C2 绘制映射常量表 ---------------- */

typedef enum {
    SHAPE_CIRCLE = 0,   /* 红圆 */
    SHAPE_SQUARE,       /* 黄方 */
    SHAPE_TRIANGLE,     /* 绿三角 */
    SHAPE_DIAMOND,      /* 紫菱形 */
    SHAPE_HEXAGON       /* 蓝六边形 */
} GemShape;

typedef enum {
    MARK_NONE = 0,
    MARK_ARROW_H,       /* LineH 横箭头 */
    MARK_ARROW_V,       /* LineV 竖箭头 */
    MARK_STAR,          /* Bomb 星形 */
    MARK_RAINBOW_RING   /* Rainbow 彩虹环 */
} SpecialMark;

/* 颜色 -> 形状（按 GemColor 下标对应，不写 if/else 长链） */
static const GemShape kColorShape[5] = {
    SHAPE_CIRCLE, SHAPE_TRIANGLE, SHAPE_SQUARE, SHAPE_DIAMOND, SHAPE_HEXAGON
};

/* 特殊类型 -> 标记（按 Special 下标对应） */
static const SpecialMark kSpecialMark[5] = {
    MARK_NONE, MARK_ARROW_H, MARK_ARROW_V, MARK_STAR, MARK_RAINBOW_RING
};

static const COLORREF kGemFill[5] = {
    RGB(232, 72, 72),    /* 红 */
    RGB(64, 196, 110),   /* 绿 */
    RGB(245, 198, 55),   /* 黄 */
    RGB(166, 96, 228),   /* 紫 */
    RGB(66, 142, 244)    /* 蓝 */
};

static const COLORREF kGemEdge[5] = {
    RGB(140, 28, 28),
    RGB(20, 110, 55),
    RGB(160, 120, 15),
    RGB(88, 42, 145),
    RGB(28, 78, 168)
};

static const COLORREF kGemLight[5] = {
    RGB(255, 165, 165),
    RGB(150, 238, 182),
    RGB(255, 240, 165),
    RGB(220, 178, 255),
    RGB(160, 206, 255)
};

static const COLORREF kRainbow[6] = {
    RGB(255, 80, 80), RGB(255, 160, 50), RGB(250, 225, 70),
    RGB(70, 210, 100), RGB(70, 150, 255), RGB(180, 105, 255)
};

/* 五角星顶点（单位圆，外顶点/内顶点交替，从正上方开始） */
static const double kStarPts[10][2] = {
    {  0.0000, -1.0000 }, {  0.5878, -0.8090 }, {  0.9511, -0.3090 },
    {  0.9511,  0.3090 }, {  0.5878,  0.8090 }, {  0.0000,  1.0000 },
    { -0.5878,  0.8090 }, { -0.9511,  0.3090 }, { -0.9511, -0.3090 },
    { -0.5878, -0.8090 }
};

/* 六边形顶点（单位圆，尖角朝上） */
static const double kHexPts[6][2] = {
    {  0.0000, -1.0000 }, {  0.8660, -0.5000 }, {  0.8660,  0.5000 },
    {  0.0000,  1.0000 }, { -0.8660,  0.5000 }, { -0.8660, -0.5000 }
};

/* 彩虹环 6 段弧的端点（数学角度 0°,60°,...,360°，y 轴向上） */
static const double kRingPts[7][2] = {
    {  1.0000,  0.0000 }, {  0.5000,  0.8660 }, { -0.5000,  0.8660 },
    { -1.0000,  0.0000 }, { -0.5000, -0.8660 }, {  0.5000, -0.8660 },
    {  1.0000,  0.0000 }
};

/* ---------------- 内部状态 ---------------- */

typedef enum {
    ANIM_NONE = 0,
    ANIM_INVALID,       /* 非法交换：交换后弹回 */
    ANIM_TURN           /* 合法回合：交换 → 各轮消除/下落 */
} AnimMode;

typedef enum {
    STAGE_SWAP = 0,
    STAGE_CLEAR,
    STAGE_FALL
} AnimStage;

struct GameView {
    GameController* ctrl;
    HWND hwnd;

    ViewScreen screen;              /* 当前画面 */
    const LevelConfig* levels;      /* 关卡表（main.c 的 kLevels，View 不负责释放） */
    int levelCount;
    int levelPage;                  /* 选关当前页，从 0 开始 */
    int pendingLevel;               /* 选关任务弹窗对应的关卡下标，-1 表示未打开 */

    HDC memDC;
    HBITMAP memBmp;
    HBITMAP oldBmp;

    HFONT fontTitle;
    HFONT fontNormal;
    HFONT fontSmall;
    HFONT fontButton;
    HFONT fontBig;
    HFONT fontHuge;

    HPEN gemPen[5];
    HBRUSH gemBrush[5];
    HBRUSH gemLightBrush[5];

    int running;
    int dirty;

    int mouseX;
    int mouseY;
    int hover;

    /* 渲染期临时状态 */
    double dim;         /* 0 = 正常，越大越暗（结算遮罩时压暗底层） */
    double gemAlpha;    /* 底层宝石整体透明度 */

    /* 提示高亮 */
    int hintValid;
    Pos hintA;
    Pos hintB;
    ULONGLONG hintUntil;

    /* 状态栏提示文字 */
    wchar_t statusText[64];
    ULONGLONG statusUntil;

    /* 动画状态 */
    AnimMode animMode;
    AnimStage animStage;
    ULONGLONG stageStart;
    int animStep;
    int animStepCount;
    Pos animA;
    Pos animB;
    BoardState swapBoard;
    BoardState curBefore;
    BoardState curAfter;
    Pos curCleared[MAX_CELLS];
    int curClearedCount;
    Pos curSpawns[MAX_CELLS];
    int curSpawnCount;
    int curCombo;

    /* 分数展示动画：按轮累加显示分数，得分飘字飞向左上角总分 */
    int animScoreShown;             /* 动画期间 HUD 实际显示的分数 */
    int animGoalShown;              /* 动画期间 HUD 实际显示的收集进度（收集关） */
    int curStepScore;               /* 当前轮消除得分 */
    int curStepGoalGain;            /* 当前轮消除新增的目标色宝石颗数（收集关） */
    double flyStartX;               /* 本轮得分飘字起点（棋盘坐标） */
    double flyStartY;
    ULONGLONG scoreFlashUntil;      /* 总分/收集进度金色闪烁截止时间 */

    /* 特效与结算动画 */
    EffectMgr* fx;                  /* 轻量粒子/光束/冲击环管理器 */
    int overlayShown;               /* 结算遮罩是否已触发入场特效 */
    ULONGLONG overlayStart;         /* 结算遮罩出现时刻（星星依次弹入） */
    int overlayStars;               /* 当前结算星级（0~3） */
    int clickFlash;                 /* 最近一次点击用于按钮按下态 */
    ULONGLONG clickFlashUntil;
    ULONGLONG popupStart;           /* 关卡详情弹窗打开时刻（星级节点依次亮起） */
};

/* ---------------- 小工具 ---------------- */

static double clamp01(double t)
{
    if (t < 0.0) return 0.0;
    if (t > 1.0) return 1.0;
    return t;
}

static double ease_out(double t)
{
    double u;
    t = clamp01(t);
    u = 1.0 - t;
    return 1.0 - u * u * u;
}

static COLORREF blend_color(COLORREF fg, COLORREF bg, double a)
{
    int r, g, b;
    if (a <= 0.0) return bg;
    if (a >= 1.0) return fg;
    r = (int)(GetRValue(fg) * a + GetRValue(bg) * (1.0 - a) + 0.5);
    g = (int)(GetGValue(fg) * a + GetGValue(bg) * (1.0 - a) + 0.5);
    b = (int)(GetBValue(fg) * a + GetBValue(bg) * (1.0 - a) + 0.5);
    return RGB(r, g, b);
}

static COLORREF dimmed(const GameView* v, COLORREF c)
{
    if (!v || v->dim <= 0.0) return c;
    return blend_color(c, RGB(8, 10, 18), 1.0 - v->dim);
}

static COLORREF cell_bg_color(int r, int c)
{
    return ((r + c) & 1) ? RGB(50, 58, 86) : RGB(43, 50, 76);
}

static void wcopy(wchar_t* dst, size_t cap, const wchar_t* src)
{
    size_t i = 0;
    if (!dst || cap == 0) return;
    if (src) {
        while (src[i] && i + 1 < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = L'\0';
}

static void wappend(wchar_t* dst, size_t cap, const wchar_t* src)
{
    size_t len = 0;
    if (!dst || cap == 0) return;
    while (len < cap && dst[len]) len++;
    if (len + 1 >= cap) return;
    wcopy(dst + len, cap - len, src);
}

static void wappend_int(wchar_t* dst, size_t cap, int value)
{
    wchar_t tmp[16];
    wchar_t out[16];
    int n = 0;
    int i;
    unsigned int u;
    if (value < 0) {
        wappend(dst, cap, L"-");
        u = (unsigned int)(-(value + 1)) + 1u;
    } else {
        u = (unsigned int)value;
    }
    if (u == 0) tmp[n++] = L'0';
    while (u > 0 && n < 15) {
        tmp[n++] = (wchar_t)(L'0' + (u % 10u));
        u /= 10u;
    }
    for (i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = L'\0';
    wappend(dst, cap, out);
}

/* 拓展功能06：收集目标颜色名称（按 GemColor 下标，越界按红色） */
static const wchar_t* goal_color_name(int color)
{
    static const wchar_t* kNames[5] = { L"红色", L"绿色", L"黄色", L"紫色", L"蓝色" };
    if (color < 0 || color > 4) color = 0;
    return kNames[color];
}

/* 点击特殊宝石时在倍率下方文本框显示的名字、效果与彩虹宝石组合玩法 */
static const wchar_t* special_gem_description(Special sp)
{
    switch (sp) {
    case SPECIAL_LINE_H:
        return L"行宝石（横线）\n效果：清除整行\n彩虹组合：清5×5\n并转普通宝石保留";
    case SPECIAL_LINE_V:
        return L"列宝石（竖线）\n效果：清除整列\n彩虹组合：清5×5\n并转普通宝石保留";
    case SPECIAL_BOMB:
        return L"炸弹宝石\n效果：清除周围3×3\n彩虹组合：清5×5\n并转普通宝石保留";
    case SPECIAL_RAINBOW:
        return L"彩虹宝石\n效果：清除同色连通块\n双彩虹：交换清全屏\n彩虹+特殊：清5×5\n并把特殊转普通";
    default:
        return NULL;
    }
}

static int pos_equal(Pos a, Pos b)
{
    return a.r == b.r && a.c == b.c;
}

static int pos_in_list(const Pos* list, int count, int r, int c)
{
    int i;
    for (i = 0; i < count; i++) {
        if (list[i].r == r && list[i].c == c) return 1;
    }
    return 0;
}

/* ---------------- A-C1 像素坐标转棋盘格 ---------------- */

Pos view_pixel_to_cell(int x, int y, int boardX, int boardY, int cellSize)
{
    Pos none;
    int c, r;
    none.r = -1;
    none.c = -1;
    if (cellSize <= 0) return none;
    if (x < boardX || y < boardY) return none;
    c = (x - boardX) / cellSize;
    r = (y - boardY) / cellSize;
    if (r < 0 || r >= BOARD_ROWS || c < 0 || c >= BOARD_COLS) return none;
    none.r = r;
    none.c = c;
    return none;
}

/* ---------------- 基础绘制 ---------------- */

static void draw_text(HDC dc, HFONT font, COLORREF color, const wchar_t* text,
                      int x, int y, int w, int h, UINT flags)
{
    gfx_text_hfont(dc, font, color, text, x, y, w, h, flags);
}

static void draw_cell_frame(HDC dc, int r, int c, COLORREF color, int width, int inset)
{
    int x1 = BOARD_X + c * CELL_SIZE + inset;
    int y1 = BOARD_Y + r * CELL_SIZE + inset;
    int x2 = BOARD_X + (c + 1) * CELL_SIZE - inset;
    int y2 = BOARD_Y + (r + 1) * CELL_SIZE - inset;
    gfx_cell_frame(dc, x1, y1, x2, y2, color, width, 1.0f);
}

/* ---------------- 宝石绘制（预渲染贴图 + 特殊标记叠加层） ---------------- */

static void draw_gem_ex(GameView* v, HDC dc, double cx, double cy, double scale,
                        Gem g, double alpha, COLORREF bg)
{
    double eff = alpha * (v ? v->gemAlpha : 1.0);
    (void)bg;
    if (eff <= 0.02) return;
    gem_draw(dc, (float)cx, (float)cy, (float)CELL_SIZE, (float)scale,
             (int)g.color, (int)g.special, (float)eff, (double)GetTickCount64());
}

/* ---------------- 棋盘背景与内容渲染 ---------------- */

static void draw_board_background(GameView* v, HDC dc)
{
    (void)v;
    gfx_board_slot(dc, BOARD_X, BOARD_Y, CELL_SIZE, BOARD_COLS, BOARD_ROWS, 1.0f);
}

static void render_swap_positions(GameView* v, HDC dc, const BoardState* b,
                                  Pos a, Pos bpos, double f)
{
    int r, c;
    double ax, ay, bx, by;
    Gem ga, gb;
    COLORREF bgA, bgB;

    if (!b) return;

    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            Pos p;
            p.r = r;
            p.c = c;
            if (pos_equal(p, a) || pos_equal(p, bpos)) continue;
            draw_gem_ex(v, dc,
                        BOARD_X + (c + 0.5) * CELL_SIZE,
                        BOARD_Y + (r + 0.5) * CELL_SIZE,
                        1.0, b->cells[r][c], 1.0,
                        dimmed(v, cell_bg_color(r, c)));
        }
    }

    if (!board_in_bounds(a.r, a.c) || !board_in_bounds(bpos.r, bpos.c)) return;
    ax = BOARD_X + (a.c + 0.5) * CELL_SIZE;
    ay = BOARD_Y + (a.r + 0.5) * CELL_SIZE;
    bx = BOARD_X + (bpos.c + 0.5) * CELL_SIZE;
    by = BOARD_Y + (bpos.r + 0.5) * CELL_SIZE;
    ga = b->cells[a.r][a.c];
    gb = b->cells[bpos.r][bpos.c];
    bgA = dimmed(v, cell_bg_color(bpos.r, bpos.c));
    bgB = dimmed(v, cell_bg_color(a.r, a.c));

    /* b 格的宝石滑向 a，a 格的宝石滑向 b */
    draw_gem_ex(v, dc, bx + (ax - bx) * f, by + (ay - by) * f,
                1.04, gb, 1.0, bgA);
    draw_gem_ex(v, dc, ax + (bx - ax) * f, ay + (by - ay) * f,
                1.04, ga, 1.0, bgB);
}

static void render_clear_stage(GameView* v, HDC dc, double p, ULONGLONG elapsed)
{
    int r, c;
    int blinkOn = (((elapsed / 70) % 2) == 0);
    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            Gem g = v->curBefore.cells[r][c];
            double alpha = 1.0;
            double scale = 1.0;
            int cleared = pos_in_list(v->curCleared, v->curClearedCount, r, c);
            int spawn = pos_in_list(v->curSpawns, v->curSpawnCount, r, c);
            if (cleared) {
                alpha = blinkOn ? 1.0 : 0.22;
                scale = 1.0 + 0.14 * p;
            } else if (spawn) {
                scale = 1.0 + 0.10 * p;
            }
            draw_gem_ex(v, dc,
                        BOARD_X + (c + 0.5) * CELL_SIZE,
                        BOARD_Y + (r + 0.5) * CELL_SIZE,
                        scale, g, alpha,
                        dimmed(v, cell_bg_color(r, c)));
            if (cleared && blinkOn) {
                draw_cell_frame(dc, r, c, dimmed(v, RGB(255, 255, 255)), 2, 3);
            }
            if (spawn) {
                draw_cell_frame(dc, r, c, dimmed(v, RGB(255, 226, 120)), 2, 4);
            }
        }
    }
}

static void render_fall_stage(GameView* v, HDC dc, double p)
{
    int saved;
    double e = ease_out(p);
    int c, r, k;

    saved = SaveDC(dc);
    IntersectClipRect(dc, BOARD_X - 2, BOARD_Y - 2,
                      BOARD_X + BOARD_PIX + 2, BOARD_Y + BOARD_PIX + 2);

    for (c = 0; c < BOARD_COLS; c++) {
        int survRows[BOARD_ROWS];
        int n = 0;
        int newCount;

        /* 从下往上收集本列未被清除的格（连带生成特殊宝石的保留格） */
        for (r = BOARD_ROWS - 1; r >= 0; r--) {
            if (v->curBefore.cells[r][c].color == GEM_EMPTY) continue;
            if (pos_in_list(v->curCleared, v->curClearedCount, r, c)) continue;
            if (n < BOARD_ROWS) survRows[n++] = r;
        }
        newCount = BOARD_ROWS - n;

        /* 顶部新补充的宝石：淡入并从上方轻微落入 */
        for (r = 0; r < newCount; r++) {
            Gem g = v->curAfter.cells[r][c];
            double fade, drop, cx, cy;
            COLORREF bg;
            if (g.color == GEM_EMPTY) continue;
            fade = clamp01((p - 0.05) / 0.85);
            drop = (1.0 - e) * 0.9;
            cx = BOARD_X + (c + 0.5) * CELL_SIZE;
            cy = BOARD_Y + (r + 0.5 - drop) * CELL_SIZE;
            bg = dimmed(v, cell_bg_color(r, c));
            draw_gem_ex(v, dc, cx, cy, 1.0, g, fade, bg);
        }

        /* 原有宝石下落：survRows[k] 落到 BOARD_ROWS-1-k 行 */
        for (k = 0; k < n; k++) {
            int fromR = survRows[k];
            int toR = BOARD_ROWS - 1 - k;
            double rowF = fromR + (toR - fromR) * e;
            double cx = BOARD_X + (c + 0.5) * CELL_SIZE;
            double cy = BOARD_Y + (rowF + 0.5) * CELL_SIZE;
            Gem g = v->curBefore.cells[fromR][c];
            double scale = 1.0;
            COLORREF bg = dimmed(v, cell_bg_color(toR, c));

            if (pos_in_list(v->curSpawns, v->curSpawnCount, fromR, c)) {
                /* 特殊宝石生成：从 after 取特殊类型，并做放大回弹 */
                Special sp = (Special)v->curAfter.cells[toR][c].special;
                if (sp != SPECIAL_NONE) g.special = (uint8_t)sp;
                if (p < 0.45) {
                    scale = 0.65 + (1.25 - 0.65) * (p / 0.45);
                } else {
                    scale = 1.25 - 0.25 * ((p - 0.45) / 0.55);
                }
            }
            draw_gem_ex(v, dc, cx, cy, scale, g, 1.0, bg);
        }
    }

    RestoreDC(dc, saved);
}

static void render_idle_board(GameView* v, HDC dc, const HudState* hud)
{
    const BoardModel* b = controller_board(v->ctrl);
    int r, c;
    ULONGLONG now = GetTickCount64();
    int selR = hud->selected.r, selC = hud->selected.c;
    int hasSel = (selR >= 0 && selR < BOARD_ROWS && selC >= 0 && selC < BOARD_COLS);
    double pulse = 0.5 + 0.5 * sin((double)now * 0.0055);

    if (!b) return;

    /* 选中态：金色呼吸光晕（先于宝石绘制，形成背光） */
    if (hasSel) {
        int sx1 = BOARD_X + selC * CELL_SIZE + 2;
        int sy1 = BOARD_Y + selR * CELL_SIZE + 2;
        gfx_selected_glow(dc, sx1, sy1, sx1 + CELL_SIZE - 4, sy1 + CELL_SIZE - 4,
                          (float)pulse, 1.0f);
    }

    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            float sc = 1.0f;
            if (hasSel && r == selR && c == selC) {
                sc = 1.06f + 0.018f * (float)pulse;   /* 选中放大 1.06 + 呼吸 */
            }
            draw_gem_ex(v, dc,
                        BOARD_X + (c + 0.5) * CELL_SIZE,
                        BOARD_Y + (r + 0.5) * CELL_SIZE,
                        sc, b->grid[r][c], 1.0,
                        cell_bg_color(r, c));
        }
    }

    /* 提示高亮（两格脉冲） */
    if (v->hintValid) {
        if (now >= v->hintUntil) {
            v->hintValid = 0;
        } else {
            double hp = 0.5 + 0.5 * sin((double)now / 140.0);
            float ha = (((now / 280) % 2) == 0) ? 1.0f : 0.62f;
            if (v->hintA.r >= 0) {
                int x1 = BOARD_X + v->hintA.c * CELL_SIZE + 3;
                int y1 = BOARD_Y + v->hintA.r * CELL_SIZE + 3;
                gfx_hint_frame(dc, x1, y1, x1 + CELL_SIZE - 6, y1 + CELL_SIZE - 6,
                               (float)hp, ha);
            }
            if (v->hintB.r >= 0) {
                int x1 = BOARD_X + v->hintB.c * CELL_SIZE + 3;
                int y1 = BOARD_Y + v->hintB.r * CELL_SIZE + 3;
                gfx_hint_frame(dc, x1, y1, x1 + CELL_SIZE - 6, y1 + CELL_SIZE - 6,
                               (float)hp, ha);
            }
        }
    }
}

static void render_board_content(GameView* v, HDC dc, const HudState* hud)
{
    ULONGLONG now = GetTickCount64();

    if (v->animMode == ANIM_NONE) {
        render_idle_board(v, dc, hud);
        return;
    }

    if (v->animMode == ANIM_INVALID) {
        ULONGLONG elapsed = now - v->stageStart;
        double f;
        if (elapsed < DUR_SWAP) {
            f = ease_out((double)elapsed / (double)DUR_SWAP);
        } else {
            double back = (double)(elapsed - DUR_SWAP) / (double)DUR_SWAP;
            f = 1.0 - ease_out(back);
        }
        render_swap_positions(v, dc, &v->swapBoard, v->animA, v->animB, f);
        return;
    }

    if (v->animStage == STAGE_SWAP) {
        double t = clamp01((double)(now - v->stageStart) / (double)DUR_SWAP);
        render_swap_positions(v, dc, &v->swapBoard, v->animA, v->animB, ease_out(t));
    } else if (v->animStage == STAGE_CLEAR) {
        ULONGLONG elapsed = now - v->stageStart;
        double t = clamp01((double)elapsed / (double)DUR_CLEAR);
        render_clear_stage(v, dc, t, elapsed);
    } else {
        double t = clamp01((double)(now - v->stageStart) / (double)DUR_FALL);
        render_fall_stage(v, dc, t);
    }
}

/* ---------------- HUD、按钮、提示、遮罩 ---------------- */

/* 当前是不是最后一关（关卡下标从 0 开始） */
static int is_last_level(const GameView* v, const HudState* hud)
{
    if (!v || !hud) return 1;
    return hud->level >= v->levelCount - 1;
}

static int view_hit_test(GameView* v, int x, int y, const HudState* hud)
{
    POINT pt;
    pt.x = x;
    pt.y = y;
    if (hud->phase == PHASE_LEVEL_CLEAR || hud->phase == PHASE_GAME_OVER) {
        if (PtInRect(&kOverlayBtnBack, pt)) return BTN_OVERLAY_BACK;
        if (PtInRect(&kOverlayBtnRestart, pt)) return BTN_OVERLAY_RESTART;
        if (hud->phase == PHASE_LEVEL_CLEAR && !is_last_level(v, hud) &&
            PtInRect(&kOverlayBtnNext, pt)) {
            return BTN_OVERLAY_NEXT;
        }
        return BTN_NONE;
    }
    if (hud->phase != PHASE_IDLE || v->animMode != ANIM_NONE) return BTN_NONE;
    if (PtInRect(&kBtnUndo, pt)) return BTN_UNDO;
    if (PtInRect(&kBtnHint, pt)) return BTN_HINT;
    if (PtInRect(&kBtnRestart, pt)) return BTN_RESTART;
    if (PtInRect(&kBtnGameBack, pt)) return BTN_BACK;
    return BTN_NONE;
}

/* 主界面按钮命中 */
static int menu_hit_test(GameView* v, int x, int y)
{
    POINT pt;
    (void)v;
    pt.x = x;
    pt.y = y;
    if (PtInRect(&kBtnMenuStart, pt)) return BTN_MENU_START;
    if (PtInRect(&kBtnMenuRules, pt)) return BTN_MENU_RULES;
    if (PtInRect(&kBtnMenuExit, pt)) return BTN_MENU_EXIT;
    return BTN_NONE;
}

/* 规则说明界面按钮命中 */
static int rules_hit_test(GameView* v, int x, int y)
{
    POINT pt;
    (void)v;
    pt.x = x;
    pt.y = y;
    if (PtInRect(&kBtnRulesBack, pt)) return BTN_RULES_BACK;
    return BTN_NONE;
}

/* 当前页内第 slot 张卡片（0..5）的矩形；固定 2×3 布局，第二行留空给以后的关卡 */
static int level_card_rect(int slot, RECT* out)
{
    int cardW, cardH, gap = SELECT_CARD_GAP;
    int areaW = SELECT_AREA_RIGHT - SELECT_AREA_LEFT;
    int areaH = SELECT_AREA_BOTTOM - SELECT_AREA_TOP;
    int startX, r, c;
    if (!out || slot < 0 || slot >= SELECT_PER_PAGE) return 0;
    cardW = (areaW - (SELECT_COLS - 1) * gap) / SELECT_COLS;
    cardH = (areaH - (SELECT_ROWS - 1) * gap) / SELECT_ROWS;
    startX = SELECT_AREA_LEFT + (areaW - (SELECT_COLS * cardW + (SELECT_COLS - 1) * gap)) / 2;
    r = slot / SELECT_COLS;
    c = slot % SELECT_COLS;
    out->left = startX + c * (cardW + gap);
    out->top = SELECT_AREA_TOP + r * (cardH + gap);
    out->right = out->left + cardW;
    out->bottom = out->top + cardH;
    return 1;
}

/* 关卡总页数，至少 1 页 */
static int level_page_count(const GameView* v)
{
    if (!v || v->levelCount <= 0) return 1;
    return (v->levelCount + SELECT_PER_PAGE - 1) / SELECT_PER_PAGE;
}

/* 选关界面命中：返回按钮、翻页按钮（只有一页时灰掉不响应）或当前页的关卡卡片 */
static int select_hit_test(GameView* v, int x, int y)
{
    POINT pt;
    RECT rc;
    int slot, idx;
    int pages = level_page_count(v);
    pt.x = x;
    pt.y = y;
    if (PtInRect(&kBtnSelectBack, pt)) return BTN_SELECT_BACK;
    if (v->levelPage > 0 && PtInRect(&kBtnPagePrev, pt)) return BTN_PAGE_PREV;
    if (v->levelPage + 1 < pages && PtInRect(&kBtnPageNext, pt)) return BTN_PAGE_NEXT;
    for (slot = 0; slot < SELECT_PER_PAGE; slot++) {
        idx = v->levelPage * SELECT_PER_PAGE + slot;
        if (idx >= v->levelCount) break;
        if (level_card_rect(slot, &rc) && PtInRect(&rc, pt)) return BTN_LEVEL_BASE + idx;
    }
    return BTN_NONE;
}

static void draw_button(GameView* v, HDC dc, const RECT* rc, const wchar_t* label,
                        int enabled, int hover, int overlayStyle, COLORREF accent)
{
    int pressed;
    GfxButtonStyle style;
    ULONGLONG now = GetTickCount64();
    (void)accent;
    pressed = enabled && hover && v && v->clickFlash && now < v->clickFlashUntil;
    if (!enabled) style = GFX_BTN_NORMAL;
    else if (overlayStyle) style = GFX_BTN_GREEN;
    else style = GFX_BTN_NORMAL;
    gfx_button(dc, rc, label, enabled, hover, pressed, style);
}

static void draw_hud(GameView* v, HDC dc, const HudState* hud)
{
    wchar_t buf[128];
    int comboShow;
    double ratio;
    ULONGLONG now = GetTickCount64();
    int barX = 28, barY = 54, barW = 744, barH = 20;
    int lowMoves;

    /* 顶部玻璃条 */
    gfx_glass_card(dc, 12, 8, WIN_W - 12, 96, 14, GFX_ACCENT_BLUE, 1, 0, 1.0f);

    /* 关卡 */
    wcopy(buf, 64, L"第 ");
    wappend_int(buf, 64, hud->level + 1);
    wappend(buf, 64, L" 关");
    gfx_text_gold(dc, GFX_FONT_TITLE, buf, 26, 12, 128, 34,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 分数 / 收集进度（拓展功能06） */
    gfx_capsule(dc, 158, 16, 410, 48, RGB(16, 22, 46), RGB(88, 118, 184), 1.0f);
    if (hud->goalCount > 0) {
        wcopy(buf, 128, L"收集 ");
        wappend(buf, 128, goal_color_name(hud->goalColor));
        wappend(buf, 128, L" ");
        wappend_int(buf, 128, hud->goalCollected);
        wappend(buf, 128, L" / ");
        wappend_int(buf, 128, hud->goalCount);
    } else {
        wcopy(buf, 128, L"分数 ");
        wappend_int(buf, 128, hud->score);
        wappend(buf, 128, L" / ");
        wappend_int(buf, 128, hud->target);
    }
    {
        /* 得分到达时总分变为金色并闪烁 0.3s */
        COLORREF scoreCol = RGB(232, 238, 250);
        if (now < v->scoreFlashUntil) {
            scoreCol = (((now / 75) % 2) == 0) ? RGB(255, 214, 90) : RGB(255, 247, 210);
        }
        draw_text(dc, v->fontNormal, scoreCol, buf,
                  170, 16, 232, 32, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    /* 剩余步数 */
    lowMoves = (hud->movesLeft <= 3);
    gfx_capsule(dc, 420, 16, 592, 48, RGB(16, 22, 46),
                lowMoves ? RGB(214, 92, 92) : RGB(88, 118, 184), 1.0f);
    wcopy(buf, 96, L"剩余步数 ");
    wappend_int(buf, 96, hud->movesLeft);
    draw_text(dc, v->fontNormal,
              lowMoves ? RGB(255, 130, 120) : RGB(232, 238, 250),
              buf, 432, 16, 150, 32, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 连击 */
    comboShow = (v->animMode == ANIM_TURN && v->animStage != STAGE_SWAP && v->curCombo > 0)
              ? v->curCombo : 1;
    gfx_capsule(dc, 602, 16, 776, 48, RGB(16, 22, 46),
                comboShow > 1 ? RGB(255, 188, 92) : RGB(88, 118, 184), 1.0f);
    wcopy(buf, 64, L"连击 ×");
    wappend_int(buf, 64, comboShow);
    draw_text(dc, v->fontNormal,
              comboShow > 1 ? RGB(255, 196, 100) : RGB(232, 238, 250),
              buf, 614, 16, 152, 32, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 目标进度条：以 3 星边界为满值，并标出 1/2/3 星里程碑 */
    {
        const LevelConfig* lv = NULL;
        double value;
        double base;
        double maxv;
        double marks[3];
        int markCount = 0;
        float pulse;

        if (v && v->levels && hud->level >= 0 && hud->level < v->levelCount) {
            lv = &v->levels[hud->level];
        }
        if (hud->goalCount > 0) {
            value = (double)hud->goalCollected;
            base = (double)hud->goalCount;
        } else {
            value = (double)hud->score;
            base = (double)hud->target;
        }
        if (base <= 0.0) base = 1.0;
        maxv = base;
        if (lv) {
            if (lv->star2 > maxv) maxv = (double)lv->star2;
            if (lv->star3 > maxv) maxv = (double)lv->star3;
        }
        ratio = clamp01(value / maxv);

        marks[markCount++] = base / maxv;
        if (lv && lv->star2 > base) marks[markCount++] = (double)lv->star2 / maxv;
        if (lv && lv->star3 > (lv->star2 > base ? lv->star2 : base)) {
            marks[markCount++] = (double)lv->star3 / maxv;
        }
        {
            float markF[3];
            int i;
            for (i = 0; i < markCount; i++) markF[i] = (float)marks[i];
            pulse = 0.5f + 0.5f * (float)sin((double)now * 0.006);
            gfx_progress_bar(dc, barX, barY, barW, barH, (float)ratio, pulse,
                             markF, markCount);
        }
    }
}

static void draw_side_panel(GameView* v, HDC dc, const HudState* hud)
{
    wchar_t buf[96];
    int enabled = (hud->phase == PHASE_IDLE && v->animMode == ANIM_NONE);
    int comboShow = (v->animMode == ANIM_TURN && v->animStage != STAGE_SWAP && v->curCombo > 0)
                  ? v->curCombo : 1;
    ULONGLONG now = GetTickCount64();
    float pulse = 0.5f + 0.5f * (float)sin((double)now * 0.008);

    draw_button(v, dc, &kBtnUndo, L"撤销", enabled, v->hover == BTN_UNDO, 0, 0);
    draw_button(v, dc, &kBtnHint, L"提示", enabled, v->hover == BTN_HINT, 0, 0);
    draw_button(v, dc, &kBtnRestart, L"重开", enabled, v->hover == BTN_RESTART, 0, 0);

    /* 连击倍率卡片：连击时金色脉冲发光 */
    gfx_glass_card(dc, PANEL_X, 326, PANEL_X + PANEL_W, 456, 14,
                   comboShow > 1 ? GFX_ACCENT_GOLD : GFX_ACCENT_NEUTRAL,
                   1, comboShow > 1, 1.0f);
    draw_text(dc, v->fontSmall, RGB(162, 176, 208), L"连击倍率",
              PANEL_X, 336, PANEL_W, 24, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    wcopy(buf, 64, L"×");
    wappend_int(buf, 64, comboShow);
    draw_text(dc, v->fontBig,
              comboShow > 1 ? RGB(255, 196, 100) : RGB(205, 214, 235),
              buf, PANEL_X, 366, PANEL_W, 76, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 状态 / 操作说明卡片 */
    gfx_glass_card(dc, PANEL_X, 470, PANEL_X + PANEL_W, 574, 14,
                   GFX_ACCENT_NEUTRAL, 1, 0, 1.0f);
    {
        const wchar_t* spDesc = NULL;
        if (hud->selected.r >= 0 && hud->selected.c >= 0) {
            const BoardModel* b = controller_board(v->ctrl);
            const Gem* g = b ? board_at(b, hud->selected.r, hud->selected.c) : NULL;
            if (g && g->special != SPECIAL_NONE) {
                spDesc = special_gem_description((Special)g->special);
            }
        }
        if (spDesc) {
            draw_text(dc, v->fontSmall, RGB(140, 232, 255), spDesc,
                      PANEL_X + 8, 470, PANEL_W - 16, 104,
                      DT_CENTER | DT_VCENTER | DT_WORDBREAK);
            draw_button(v, dc, &kBtnGameBack, L"返回选关", enabled, v->hover == BTN_BACK, 0, 0);
            return;
        }
    }
    if (v->statusText[0] && now < v->statusUntil) {
        draw_text(dc, v->fontSmall, RGB(255, 220, 130), v->statusText,
                  PANEL_X + 8, 470, PANEL_W - 16, 104,
                  DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    } else if (v->hintValid && now < v->hintUntil) {
        draw_text(dc, v->fontSmall, RGB(140, 240, 255),
                  L"已高亮一组\n可交换的相邻宝石",
                  PANEL_X + 8, 470, PANEL_W - 16, 104,
                  DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    } else {
        draw_text(dc, v->fontSmall, RGB(162, 176, 208),
                  L"点击一颗宝石选中\n再点相邻宝石交换",
                  PANEL_X + 8, 470, PANEL_W - 16, 104,
                  DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    }

    draw_button(v, dc, &kBtnGameBack, L"返回选关", enabled, v->hover == BTN_BACK, 0, 0);
    (void)pulse;
}

static double ease_out_back(double t)
{
    double c1 = 1.70158, c3 = c1 + 1.0;
    double u;
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    u = t - 1.0;
    return 1.0 + c3 * u * u * u + c1 * u * u;
}

static void draw_overlay(GameView* v, HDC dc, const HudState* hud)
{
    wchar_t title[32];
    wchar_t sub[128];
    int clear = (hud->phase == PHASE_LEVEL_CLEAR);
    int canNext = clear && !is_last_level(v, hud);
    int stars = v->overlayStars;
    ULONGLONG now = GetTickCount64();
    double elapsed = (v->overlayStart && now >= v->overlayStart) ? (double)(now - v->overlayStart) : 0.0;
    int i;

    if (clear) {
        wcopy(title, 32, L"过关！");
        if (hud->goalCount > 0) {
            wcopy(sub, 128, L"收集 ");
            wappend(sub, 128, goal_color_name(hud->goalColor));
            wappend(sub, 128, L" ");
            wappend_int(sub, 128, hud->goalCollected);
            wappend(sub, 128, L" / ");
            wappend_int(sub, 128, hud->goalCount);
        } else {
            wcopy(sub, 128, L"得分 ");
            wappend_int(sub, 128, hud->score);
            wappend(sub, 128, L" / 目标 ");
            wappend_int(sub, 128, hud->target);
        }
    } else {
        wcopy(title, 32, L"挑战失败");
        if (hud->goalCount > 0) {
            wcopy(sub, 128, L"步数已用完，未完成收集目标");
        } else {
            wcopy(sub, 128, L"步数已用完，未达到目标分数");
        }
    }

    /* 过关：金色射线从面板后方旋转放射 */
    if (clear) {
        gfx_draw_rays(dc, OVERLAY_X + OVERLAY_W * 0.5f, OVERLAY_Y + 140.0f,
                      255.0f, 0.62f, (float)(now * 0.00035));
    }

    /* 玻璃面板：过关绿色/金色光晕，失败红色光晕 */
    gfx_glass_card(dc, OVERLAY_X, OVERLAY_Y,
                   OVERLAY_X + OVERLAY_W, OVERLAY_Y + OVERLAY_H,
                   18, clear ? GFX_ACCENT_GREEN : GFX_ACCENT_RED,
                   1, 1, 1.0f);
    /* 内侧金色细描边（过关） */
    if (clear) {
        gfx_cell_frame(dc, OVERLAY_X + 4, OVERLAY_Y + 4,
                       OVERLAY_X + OVERLAY_W - 4, OVERLAY_Y + OVERLAY_H - 4,
                       RGB(255, 220, 120), 1, 0.55f);
    }

    if (clear) {
        gfx_text_gold(dc, GFX_FONT_HUGE, title,
                      OVERLAY_X, OVERLAY_Y + 10, OVERLAY_W, 58,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        draw_text(dc, v->fontHuge, RGB(255, 172, 164), title,
                  OVERLAY_X, OVERLAY_Y + 12, OVERLAY_W, 54,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    draw_text(dc, v->fontNormal, RGB(220, 228, 246), sub,
              OVERLAY_X + 12, OVERLAY_Y + 72, OVERLAY_W - 24, 34,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 结算星级：逐颗弹入（间隔 150ms） */
    for (i = 0; i < 3; i++) {
        double cx = OVERLAY_X + OVERLAY_W / 2.0 + (i - 1) * 62.0;
        double cy = OVERLAY_Y + 150.0;
        if (i < stars) {
            double local = elapsed - i * 150.0;
            if (local < 0.0) {
                gfx_draw_star(dc, (float)cx, (float)cy, 18.0f, 0, 0.0f, 0.55f, 0.0f);
            } else {
                double t = local / 260.0;
                double s = ease_out_back(t > 1.0 ? 1.0 : t);
                double angle = 0.09 * sin((double)now * 0.0025 + i);
                double shimmer = ((now / 180 + (ULONGLONG)i * 2) % 6 == 0) ? 0.9 : 0.55;
                if (t < 1.0) angle += (1.0 - t) * (i % 2 == 0 ? -0.8 : 0.8) * 2.4;
                gfx_draw_star(dc, (float)cx, (float)cy,
                              (float)(22.0 * (0.35 + 0.65 * s)), 1,
                              (float)angle, 1.0f, (float)shimmer);
            }
        } else {
            gfx_draw_star(dc, (float)cx, (float)cy, 22.0f, 0, 0.0f, 1.0f, 0.0f);
        }
    }

    draw_button(v, dc, &kOverlayBtnBack, L"返回选关", 1,
                v->hover == BTN_OVERLAY_BACK, 0, 0);
    draw_button(v, dc, &kOverlayBtnRestart, L"再来一局", 1,
                v->hover == BTN_OVERLAY_RESTART, 0, 0);
    draw_button(v, dc, &kOverlayBtnNext, L"下一关卡", canNext,
                v->hover == BTN_OVERLAY_NEXT, 1, RGB(66, 190, 120));
}

/* ---------------- 主界面与选关界面 ---------------- */

static void draw_menu(GameView* v, HDC dc)
{
    typedef struct { float x, y, cell; int color; float alpha, rot; } DecoGem;
    static const DecoGem kDeco[5] = {
        {  86.0f, 150.0f, 74.0f, 0, 0.34f,  16.0f },
        { 714.0f, 132.0f, 66.0f, 4, 0.32f, -20.0f },
        { 104.0f, 528.0f, 58.0f, 3, 0.28f,  24.0f },
        { 700.0f, 540.0f, 76.0f, 1, 0.30f, -14.0f },
        { 400.0f,  62.0f, 44.0f, 2, 0.22f,  10.0f }
    };
    int i;
    for (i = 0; i < 5; i++) {
        gfx_draw_gem_deco(dc, kDeco[i].x, kDeco[i].y, kDeco[i].cell,
                          kDeco[i].color, kDeco[i].alpha, kDeco[i].rot);
    }

    /* 中央玻璃底板 + 环境光 */
    gfx_glass_card(dc, 110, 100, 690, 560, 24, GFX_ACCENT_BLUE, 1, 1, 1.0f);

    /* 标题：金色渐变 + 深色投影 */
    gfx_text_gold(dc, GFX_FONT_HUGE, L"宝石消消乐",
                  0, 142, WIN_W, 92, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontNormal, RGB(182, 198, 230),
              L"8×8 三消 · 连锁得分 · 特殊宝石",
              0, 234, WIN_W, 34, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    draw_button(v, dc, &kBtnMenuStart, L"开始游戏", 1,
                v->hover == BTN_MENU_START, 0, 0);
    draw_button(v, dc, &kBtnMenuRules, L"规则说明", 1,
                v->hover == BTN_MENU_RULES, 0, 0);
    draw_button(v, dc, &kBtnMenuExit, L"退出游戏", 1,
                v->hover == BTN_MENU_EXIT, 0, 0);
}

/* 规则说明界面：基础规则 + 特殊宝石图鉴 */
static void draw_rules(GameView* v, HDC dc)
{
    typedef struct {
        int color;
        Special sp;
        GfxAccent accent;
        const wchar_t* name;
        const wchar_t* gen;
        const wchar_t* eff;
    } GalleryItem;
    static const GalleryItem kGallery[4] = {
        { GEM_RED,    SPECIAL_LINE_H,  GFX_ACCENT_RED,    L"行宝石",   L"生成：横向 4 连消除",      L"效果：清除所在整行" },
        { GEM_BLUE,   SPECIAL_LINE_V,  GFX_ACCENT_BLUE,   L"列宝石",   L"生成：纵向 4 连消除",      L"效果：清除所在整列" },
        { GEM_YELLOW, SPECIAL_BOMB,    GFX_ACCENT_GOLD,   L"炸弹宝石", L"生成：L / T 形交叉消除",   L"效果：清除周围 3×3" },
        { GEM_PURPLE, SPECIAL_RAINBOW, GFX_ACCENT_PURPLE, L"彩虹宝石", L"生成：5 颗及以上同色连线", L"效果：清除同色连通宝石" }
    };
    int i;
    ULONGLONG now = GetTickCount64();

    gfx_text_gold(dc, GFX_FONT_BIG, L"游戏规则",
                  0, 20, WIN_W, 60, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 基础规则卡片（分层玻璃） */
    gfx_glass_card(dc, 60, 92, 740, 222, 16, GFX_ACCENT_NEUTRAL, 1, 0, 1.0f);
    draw_text(dc, v->fontSmall, RGB(222, 230, 248),
              L"基础玩法：点击一颗宝石，再点相邻宝石交换；形成 3 颗及以上同色连线即可消除。",
              76, 100, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, RGB(222, 230, 248),
              L"连锁得分：连续消除会提升连击倍率，一次消除的宝石越多、得分越高。",
              76, 128, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, RGB(222, 230, 248),
              L"过关条件：在限定步数内达到目标分数，或收集足够的指定颜色宝石。",
              76, 156, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, RGB(222, 230, 248),
              L"组合与联动：相邻的行 / 列 / 炸弹宝石可交换触发组合；双彩虹交换清除全屏。",
              76, 184, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 特殊宝石图鉴 */
    gfx_text_gold(dc, GFX_FONT_BUTTON, L"特殊宝石图鉴",
                  0, 226, WIN_W, 34, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    for (i = 0; i < 4; i++) {
        int col = i % 2;
        int row = i / 2;
        int x1 = 60 + col * (330 + 20);
        int y1 = 264 + row * (126 + 14);
        int x2 = x1 + 330;
        int y2 = y1 + 126;
        Gem g;
        g.color = (uint8_t)kGallery[i].color;
        g.special = (uint8_t)kGallery[i].sp;

        /* 统一发光边框玻璃卡片 */
        gfx_glass_card(dc, x1, y1, x2, y2, 14, kGallery[i].accent, 1, 1, 1.0f);
        gem_draw(dc, (float)(x1 + 58), (float)(y1 + 63), 66.0f, 1.05f,
                 (int)g.color, (int)g.special, 1.0f, (double)now);
        draw_text(dc, v->fontButton, RGB(255, 242, 190), kGallery[i].name,
                  x1 + 116, y1 + 12, 204, 30, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        draw_text(dc, v->fontSmall, RGB(220, 228, 246), kGallery[i].gen,
                  x1 + 116, y1 + 46, 208, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        draw_text(dc, v->fontSmall, RGB(170, 184, 214), kGallery[i].eff,
                  x1 + 116, y1 + 76, 208, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    draw_button(v, dc, &kBtnRulesBack, L"返回主菜单", 1,
                v->hover == BTN_RULES_BACK, 0, 0);
}

/* 选关任务弹窗：徽章标题 + 双信息卡 + 三列星级里程碑 + 立体开始按钮 */
static void draw_level_popup(GameView* v, HDC dc, int idx)
{
    const LevelConfig* lv;
    wchar_t nameBuf[64];
    wchar_t valueBuf[128];
    wchar_t starBuf[64];
    int goalMode;
    int s1, s2, s3;
    int thr[3];
    const wchar_t* unit;
    ULONGLONG now = GetTickCount64();
    double elapsed = (v->popupStart && now >= v->popupStart) ? (double)(now - v->popupStart) : 99999.0;
    int cardTop, cardBot, lx1, lx2, rx1, rx2, cardW;
    int captionY, railY;
    float colX[3];
    int i, j;

    if (!v || idx < 0 || idx >= v->levelCount) return;
    lv = &v->levels[idx];
    if (lv->name && lv->name[0]) {
        MultiByteToWideChar(CP_UTF8, 0, lv->name, -1, nameBuf, 64);
        nameBuf[63] = L'\0';
    } else {
        wcopy(nameBuf, 64, L"关卡");
    }
    goalMode = (lv->goalCount > 0);
    s1 = goalMode ? lv->goalCount : lv->targetScore;
    s2 = (lv->star2 > 0) ? lv->star2 : s1;
    s3 = (lv->star3 > 0) ? lv->star3 : s2;
    thr[0] = s1; thr[1] = s2; thr[2] = s3;
    unit = goalMode ? L" 颗" : L" 分";

    /* 1. 弹窗容器：宽投影 + 蓝色柔光 + 双层细描边 + 内部星点/斜向微光 */
    gfx_popup_panel(dc, POPUP_X, POPUP_Y, POPUP_X + POPUP_W, POPUP_Y + POPUP_H, 18);

    /* 四角低对比切面宝石剪影装饰 */
    gfx_draw_gem_deco(dc, (float)(POPUP_X + 42), (float)(POPUP_Y + 38),
                      52.0f, 3, 0.20f, -16.0f);
    gfx_draw_gem_deco(dc, (float)(POPUP_X + POPUP_W - 42), (float)(POPUP_Y + 38),
                      48.0f, 4, 0.22f, 18.0f);
    gfx_draw_gem_deco(dc, (float)(POPUP_X + 36), (float)(POPUP_Y + POPUP_H - 36),
                      44.0f, 1, 0.15f, 14.0f);
    gfx_draw_gem_deco(dc, (float)(POPUP_X + POPUP_W - 36), (float)(POPUP_Y + POPUP_H - 36),
                      44.0f, 0, 0.15f, -12.0f);

    /* 2. 标题区：金色径向光晕 + 徽章底 + 两侧小切面宝石 + 金色渐变标题 */
    gfx_popup_title_glow(dc, (float)(POPUP_X + POPUP_W / 2), (float)(POPUP_Y + 38),
                         150.0f, 46.0f, 0.9f);
    gfx_popup_title_badge(dc, POPUP_X + 118, POPUP_Y + 6,
                          POPUP_X + POPUP_W - 118, POPUP_Y + 64, 20);
    gfx_draw_gem_deco(dc, (float)(POPUP_X + 140), (float)(POPUP_Y + 35),
                      26.0f, 3, 0.9f, 0.0f);
    gfx_draw_gem_deco(dc, (float)(POPUP_X + POPUP_W - 140), (float)(POPUP_Y + 35),
                      26.0f, 4, 0.9f, 0.0f);
    gfx_text_gold(dc, GFX_FONT_BIG, nameBuf,
                  POPUP_X, POPUP_Y + 4, POPUP_W, 60,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 3. 任务与步数：左右并排内嵌信息卡 */
    cardTop = POPUP_Y + 72;
    cardBot = POPUP_Y + 148;
    lx1 = POPUP_X + 22;
    cardW = 202;
    lx2 = lx1 + cardW;
    rx1 = lx2 + 12;
    rx2 = rx1 + cardW;
    gfx_popup_card(dc, lx1, cardTop, lx2, cardBot, 13);
    gfx_popup_card(dc, rx1, cardTop, rx2, cardBot, 13);

    /* 左卡：目标图标 + 本轮任务 + 目标值 */
    {
        float icx = (float)(lx1 + 30);
        float icy = (float)(cardTop + 38);
        gfx_popup_icon_badge(dc, icx, icy, 17.0f, RGB(255, 214, 120), 1.0f);
        if (goalMode) {
            gem_draw(dc, icx, icy, 27.0f, 1.0f, (int)lv->goalColor, 0, 1.0f, (double)now);
        } else {
            gfx_draw_star(dc, icx, icy, 8.2f, 1, 0.0f, 1.0f, 0.65f);
        }
        draw_text(dc, v->fontSmall, RGB(162, 178, 212), L"本轮任务",
                  lx1 + 53, cardTop + 8, cardW - 62, 24,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (goalMode) {
            wcopy(valueBuf, 128, L"收集 ");
            wappend(valueBuf, 128, goal_color_name(lv->goalColor));
            wappend(valueBuf, 128, L" ");
            wappend_int(valueBuf, 128, lv->goalCount);
            wappend(valueBuf, 128, L" 颗");
        } else {
            wcopy(valueBuf, 128, L"达到 ");
            wappend_int(valueBuf, 128, lv->targetScore);
            wappend(valueBuf, 128, L" 分");
        }
        draw_text(dc, v->fontNormal, RGB(242, 247, 255), valueBuf,
                  lx1 + 53, cardTop + 33, cardW - 61, 32,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    /* 右卡：沙漏图标 + 限制步数 + 步数 */
    {
        float icx = (float)(rx1 + 30);
        float icy = (float)(cardTop + 38);
        gfx_popup_icon_badge(dc, icx, icy, 17.0f, RGB(124, 222, 255), 1.0f);
        gfx_popup_hourglass(dc, icx, icy, 19.0f, RGB(168, 236, 255), 1.0f);
        draw_text(dc, v->fontSmall, RGB(162, 178, 212), L"限制步数",
                  rx1 + 53, cardTop + 8, cardW - 62, 24,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        wcopy(valueBuf, 128, L"");
        wappend_int(valueBuf, 128, lv->moves);
        wappend(valueBuf, 128, L" 步");
        draw_text(dc, v->fontNormal, RGB(242, 247, 255), valueBuf,
                  rx1 + 53, cardTop + 33, cardW - 61, 32,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    /* 4. 星级标准：横向三列里程碑（1/2/3 颗金星 + 连接光轨） */
    captionY = POPUP_Y + 150;
    draw_text(dc, v->fontSmall, RGB(255, 228, 156), L"星级标准：",
              POPUP_X, captionY, POPUP_W, 22,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    railY = POPUP_Y + 185;
    colX[0] = (float)(POPUP_X + 86);
    colX[1] = (float)(POPUP_X + POPUP_W / 2);
    colX[2] = (float)(POPUP_X + POPUP_W - 86);

    /* 已亮起列的暖光底 */
    for (i = 0; i < 3; i++) {
        double appearAt = 140.0 + i * 130.0;
        if (elapsed >= appearAt) {
            gfx_popup_milestone_glow(dc, colX[i], (float)railY,
                                     i == 0 ? 46.0f : 40.0f,
                                     i == 0 ? 0.95f : 0.62f);
        }
    }
    gfx_popup_rail(dc, colX[0], colX[2], (float)railY, 0.9f);

    for (i = 0; i < 3; i++) {
        int count = i + 1;
        double appearAt = 140.0 + i * 130.0;
        double local = (elapsed - appearAt) / 250.0;
        double pop = 1.0;
        float spacing = 15.0f;
        float totalW = (float)(count - 1) * spacing;
        if (local > 0.0 && local < 1.0) {
            pop = 0.62 + 0.38 * ease_out(local);
        }
        for (j = 0; j < count; j++) {
            float sx = colX[i] - totalW * 0.5f + (float)j * spacing;
            if (elapsed >= appearAt) {
                gfx_draw_star(dc, sx, (float)railY, (float)(6.8 * pop), 1, 0.0f, 1.0f,
                              i == 0 ? 0.95f : 0.72f);
            } else {
                gfx_draw_star(dc, sx, (float)railY, 6.2f, 0, 0.0f, 0.8f, 0.0f);
            }
        }
        wcopy(starBuf, 64, L"");
        wappend_int(starBuf, 64, i + 1);
        wappend(starBuf, 64, L"星 ");
        wappend_int(starBuf, 64, thr[i]);
        wappend(starBuf, 64, unit);
        draw_text(dc, v->fontSmall,
                  i == 0 ? RGB(255, 232, 164) : RGB(232, 226, 204), starBuf,
                  (int)(colX[i] - 72.0f), railY + 14, 144, 24,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    /* 列间分隔点，保持原「·」分隔的阅读顺序 */
    {
        int mid1 = (int)((colX[0] + colX[1]) * 0.5f);
        int mid2 = (int)((colX[1] + colX[2]) * 0.5f);
        draw_text(dc, v->fontSmall, RGB(196, 184, 150), L"·",
                  mid1 - 10, railY + 14, 20, 24,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        draw_text(dc, v->fontSmall, RGB(196, 184, 150), L"·",
                  mid2 - 10, railY + 14, 20, 24,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    /* 5. 开始按钮：绿色水晶底 + 外发光 + 左侧播放图标 + hover 扫光 */
    draw_button(v, dc, &kBtnPopupStart, L"开始游戏", 1,
                v->hover == BTN_POPUP_START, 1, RGB(66, 190, 120));
    {
        int pressed = (v->hover == BTN_POPUP_START && v->clickFlash && now < v->clickFlashUntil);
        gfx_popup_start_fx(dc, &kBtnPopupStart, L"开始游戏",
                           v->hover == BTN_POPUP_START, pressed, now);
    }
}

static void draw_level_select(GameView* v, HDC dc)
{
    wchar_t buf[64];
    int i;
    int pages = level_page_count(v);
    ULONGLONG now = GetTickCount64();

    if (v->levelPage >= pages) v->levelPage = pages - 1;
    if (v->levelPage < 0) v->levelPage = 0;

    gfx_text_gold(dc, GFX_FONT_BIG, L"选择关卡",
                  0, 50, WIN_W, 62, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, RGB(162, 176, 208),
              L"点击关卡卡片开始挑战",
              0, 112, WIN_W, 26, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (v->levelCount <= 0) {
        draw_text(dc, v->fontNormal, RGB(190, 200, 222),
                  L"暂无关卡",
                  0, 300, WIN_W, 40, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    for (i = 0; i < SELECT_PER_PAGE; i++) {
        RECT rc;
        int idx = v->levelPage * SELECT_PER_PAGE + i;
        const LevelConfig* lv;
        int hov, dy;
        wchar_t nameBuf[64];
        if (idx >= v->levelCount) break;
        lv = &v->levels[idx];
        hov = (v->hover == BTN_LEVEL_BASE + idx);
        if (!level_card_rect(i, &rc)) continue;
        if (lv->name && lv->name[0]) {
            MultiByteToWideChar(CP_UTF8, 0, lv->name, -1, nameBuf, 64);
            nameBuf[63] = L'\0';
        } else {
            wcopy(nameBuf, 64, L"关卡");
        }
        dy = hov ? -2 : 0;

        /* 卡片：玻璃渐变，hover 上浮并带金色发光边框 */
        gfx_glass_card(dc, rc.left, rc.top + dy, rc.right, rc.bottom + dy, 16,
                       hov ? GFX_ACCENT_GOLD : GFX_ACCENT_BLUE,
                       1, hov, 1.0f);
        /* 卡片底部装饰宝石水印 */
        gfx_draw_gem_deco(dc, (float)(rc.right - 46), (float)(rc.bottom - 48 + dy),
                          88.0f, lv->goalCount > 0 ? lv->goalColor : 4,
                          hov ? 0.24f : 0.15f, hov ? -10.0f : 8.0f);

        gfx_text_gold(dc, GFX_FONT_BUTTON, nameBuf,
                      rc.left + 10, rc.top + 14 + dy, rc.right - rc.left - 20, 32,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        /* 目标图标 */
        if (lv->goalCount > 0) {
            gem_draw(dc, (float)(rc.left + 24), (float)(rc.top + 65 + dy), 24.0f, 1.0f,
                     lv->goalColor, 0, 1.0f, (double)now);
        } else {
            gfx_draw_star(dc, (float)(rc.left + 24), (float)(rc.top + 65 + dy),
                          8.0f, 1, 0.0f, 1.0f, 0.45f);
        }

        if (lv->goalCount > 0) {
            wcopy(buf, 64, L"收集 ");
            wappend(buf, 64, goal_color_name(lv->goalColor));
            wappend(buf, 64, L" ");
            wappend_int(buf, 64, lv->goalCount);
            wappend(buf, 64, L" 颗");
        } else {
            wcopy(buf, 64, L"目标 ");
            wappend_int(buf, 64, lv->targetScore);
            wappend(buf, 64, L" 分");
        }
        draw_text(dc, v->fontSmall, hov ? RGB(232, 240, 255) : RGB(214, 222, 242), buf,
                  rc.left + 8, rc.top + 52 + dy, rc.right - rc.left - 16, 26,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        wcopy(buf, 64, L"步数 ");
        wappend_int(buf, 64, lv->moves);
        wappend(buf, 64, L" 步");
        draw_text(dc, v->fontSmall, hov ? RGB(200, 214, 242) : RGB(176, 190, 218), buf,
                  rc.left + 8, rc.top + 80 + dy, rc.right - rc.left - 16, 26,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    draw_button(v, dc, &kBtnPagePrev, L"<", v->levelPage > 0,
                v->hover == BTN_PAGE_PREV, 0, 0);
    draw_button(v, dc, &kBtnPageNext, L">", v->levelPage + 1 < pages,
                v->hover == BTN_PAGE_NEXT, 0, 0);

    wcopy(buf, 64, L"第 ");
    wappend_int(buf, 64, v->levelPage + 1);
    wappend(buf, 64, L" / ");
    wappend_int(buf, 64, pages);
    wappend(buf, 64, L" 页");
    draw_text(dc, v->fontSmall, RGB(162, 176, 208), buf,
              300, 592, 200, 30, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    draw_button(v, dc, &kBtnSelectBack, L"返回主菜单", 1,
                v->hover == BTN_SELECT_BACK, 0, 0);
}

/* ---------------- 整帧渲染 ---------------- */

/* 消除闪烁阶段的得分飘字：金色「+N」先出现在本轮消除位置，随后飞向左上角总分并缩小；
   收集目标关显示本轮消除的目标色宝石颗数，飞向左上角收集进度 */
static void draw_score_fly(GameView* v, HDC dc)
{
    ULONGLONG now, elapsed;
    double t, tx, ty;
    wchar_t buf[32];
    int value;
    int ghost;

    if (!v || v->animMode != ANIM_TURN || v->animStage != STAGE_CLEAR) return;

    {
        HudState hud = controller_hud(v->ctrl);
        if (hud.goalCount > 0) {
            value = v->curStepGoalGain;
            tx = 252.0;                             /* 左上角收集进度文字位置 */
        } else {
            value = v->curStepScore;
            tx = 230.0;                             /* 左上角总分文字位置 */
        }
    }
    if (value <= 0) return;
    ty = 31.0;

    now = GetTickCount64();
    elapsed = now - v->stageStart;
    t = clamp01((double)elapsed / (double)DUR_CLEAR);
    wcopy(buf, 32, L"+");
    wappend_int(buf, 32, value);

    /* 拖尾：先画较淡的历史位置 */
    for (ghost = 3; ghost >= 1; ghost--) {
        double t2 = t - ghost * 0.055;
        double fly, cx, cy, scale, alpha;
        int fs;
        if (t2 < 0.0) continue;
        if (t2 < 0.25) fly = 0.0;
        else {
            fly = clamp01((t2 - 0.25) / 0.70);
            fly = fly * fly * (3.0 - 2.0 * fly);
        }
        cx = v->flyStartX + (tx - v->flyStartX) * fly;
        cy = v->flyStartY + (ty - v->flyStartY) * fly;
        scale = 1.0 - 0.55 * fly;
        alpha = 0.26 / (double)ghost;
        fs = (int)(42.0 * scale + 0.5);
        if (fs < 14) fs = 14;
        gfx_text_fly(dc, fs, buf, (float)cx, (float)cy, (float)scale, (float)alpha);
    }

    /* 主体：缩放弹入 + 飞向 HUD */
    {
        double fly, cx, cy, scale, pop;
        int fs;
        if (t < 0.25) fly = 0.0;
        else {
            fly = clamp01((t - 0.25) / 0.70);
            fly = fly * fly * (3.0 - 2.0 * fly);   /* 平滑起步与到达 */
        }
        cx = v->flyStartX + (tx - v->flyStartX) * fly;
        cy = v->flyStartY + (ty - v->flyStartY) * fly;
        scale = 1.0 - 0.55 * fly;
        if (t < 0.16) {
            pop = 0.72 + 0.28 * ease_out(t / 0.16);
            scale *= pop;
        }
        fs = (int)(42.0 * scale + 0.5);
        if (fs < 14) fs = 14;
        gfx_text_fly(dc, fs, buf, (float)cx, (float)cy, (float)scale, 1.0f);
    }
}

static void view_render(GameView* v)
{
    HudState hud;
    HDC dc;
    int overlay;
    ULONGLONG now;

    if (!v || !v->memDC || !v->ctrl) return;
    dc = v->memDC;
    now = GetTickCount64();
    gfx_begin_frame(dc, now);
    gfx_background(dc);

    if (v->screen == SCREEN_MENU) {
        v->gemAlpha = 1.0;
        v->hover = menu_hit_test(v, v->mouseX, v->mouseY);
        draw_menu(v, dc);
        v->dirty = 0;
        gfx_end_frame();
        return;
    }
    if (v->screen == SCREEN_RULES) {
        v->gemAlpha = 1.0;
        v->hover = rules_hit_test(v, v->mouseX, v->mouseY);
        draw_rules(v, dc);
        v->dirty = 0;
        gfx_end_frame();
        return;
    }
    if (v->screen == SCREEN_LEVEL_SELECT) {
        v->gemAlpha = 1.0;
        if (v->pendingLevel >= v->levelCount) v->pendingLevel = -1;
        if (v->pendingLevel >= 0) {
            POINT pt;
            pt.x = v->mouseX;
            pt.y = v->mouseY;
            v->hover = PtInRect(&kBtnPopupStart, pt) ? BTN_POPUP_START : BTN_NONE;
            draw_level_select(v, dc);
            /* 底层压暗 + 径向聚焦到弹窗 */
            gfx_overlay_rect(dc, 0, 0, WIN_W, WIN_H, 4, 6, 20, 112);
            gfx_radial_focus(dc, 400.0f, 325.0f, 390.0f, 0.30f);
            draw_level_popup(v, dc, v->pendingLevel);
        } else {
            v->hover = select_hit_test(v, v->mouseX, v->mouseY);
            draw_level_select(v, dc);
        }
        v->dirty = 0;
        gfx_end_frame();
        return;
    }

    hud = controller_hud(v->ctrl);
    if (v->animMode == ANIM_TURN) {
        /* 动画期间按轮累加显示分数 / 收集数，等每轮金色飘字到达后再计入对应 HUD 数值 */
        hud.score = v->animScoreShown;
        if (hud.goalCount > 0) {
            hud.goalCollected = v->animGoalShown;
        }
    }
    if (v->hintValid && now >= v->hintUntil) v->hintValid = 0;
    overlay = (hud.phase == PHASE_LEVEL_CLEAR || hud.phase == PHASE_GAME_OVER);

    if (overlay) {
        if (!v->overlayShown) {
            v->overlayShown = 1;
            v->overlayStart = now;
            v->overlayStars = controller_stars(v->ctrl);
            effect_spawn_confetti(v->fx, hud.phase == PHASE_LEVEL_CLEAR);
        }
    } else {
        v->overlayShown = 0;
    }

    v->hover = view_hit_test(v, v->mouseX, v->mouseY, &hud);

    /* 结算遮罩时底层宝石降低透明度 */
    v->gemAlpha = overlay ? 0.32 : 1.0;

    {
        int shx = 0, shy = 0;
        effect_shake_offset(v->fx, &shx, &shy);
        gfx_push_translate((float)shx, (float)shy);

        draw_hud(v, dc, &hud);
        draw_board_background(v, dc);
        render_board_content(v, dc, &hud);
        draw_side_panel(v, dc, &hud);
        effect_draw_world(v->fx, dc, (float)BOARD_X, (float)BOARD_Y,
                          (float)CELL_SIZE, BOARD_COLS, BOARD_ROWS);
        if (v->animMode == ANIM_TURN && v->animStage == STAGE_CLEAR) {
            draw_score_fly(v, dc);
        }
        gfx_pop_translate();
    }

    if (overlay) {
        v->gemAlpha = 1.0;
        /* 更深的遮罩 + 径向聚焦到结算面板 */
        gfx_overlay_rect(dc, 0, 0, WIN_W, WIN_H, 4, 7, 20, 152);
        gfx_radial_focus(dc, 400.0f, 325.0f, 400.0f, 0.44f);
        if (hud.phase == PHASE_GAME_OVER) {
            gfx_vignette(dc, 130, 12, 24, 105);
        }
        draw_overlay(v, dc, &hud);
        effect_draw_overlay(v->fx, dc);
    }

    v->dirty = 0;
    gfx_end_frame();
}

static void view_present(GameView* v)
{
    HDC hdc;
    if (!v || !v->hwnd || !v->memDC) return;
    hdc = GetDC(v->hwnd);
    if (hdc) {
        BitBlt(hdc, 0, 0, WIN_W, WIN_H, v->memDC, 0, 0, SRCCOPY);
        ReleaseDC(v->hwnd, hdc);
    }
}

/* ---------------- 动画状态机 ---------------- */

static void set_status(GameView* v, const wchar_t* text, ULONGLONG duration)
{
    wcopy(v->statusText, 64, text);
    v->statusUntil = GetTickCount64() + duration;
}

static void clear_transient(GameView* v)
{
    v->hintValid = 0;
    v->statusText[0] = L'\0';
    v->statusUntil = 0;
    v->curCombo = 0;
    v->animMode = ANIM_NONE;
    v->animStep = 0;
    v->animStepCount = 0;
    v->scoreFlashUntil = 0;
    v->overlayShown = 0;
    v->overlayStart = 0;
    v->overlayStars = 0;
}

/* 进入某一轮消除阶段时生成对应特效（碎片、冲击环、光束、震屏等） */
static void spawn_step_effects(GameView* v)
{
    int i;
    if (!v || !v->fx) return;
    for (i = 0; i < v->curClearedCount; i++) {
        Pos p = v->curCleared[i];
        Gem g;
        float cx, cy;
        if (!board_in_bounds(p.r, p.c)) continue;
        g = v->curBefore.cells[p.r][p.c];
        if (g.color >= GEM_EMPTY) continue;
        cx = (float)(BOARD_X + (p.c + 0.5) * CELL_SIZE);
        cy = (float)(BOARD_Y + (p.r + 0.5) * CELL_SIZE);
        switch ((Special)g.special) {
        case SPECIAL_LINE_H:
            effect_spawn_line(v->fx, 1, p.r, (int)g.color);
            break;
        case SPECIAL_LINE_V:
            effect_spawn_line(v->fx, 0, p.c, (int)g.color);
            break;
        case SPECIAL_BOMB:
            effect_spawn_bomb(v->fx, cx, cy, (int)g.color);
            break;
        case SPECIAL_RAINBOW:
            effect_spawn_rainbow(v->fx);
            break;
        default:
            effect_spawn_clear(v->fx, cx, cy, (int)g.color, v->curCombo);
            break;
        }
    }
}

static void finish_view_animation(GameView* v)
{
    /* 先调用控制器收尾（清 kind、判定过关/失败），再清视图内动画状态 */
    controller_finish_animation(v->ctrl);
    v->animMode = ANIM_NONE;
    v->animStep = 0;
    v->animStepCount = 0;
    v->curCombo = 0;
    v->dirty = 1;
}

/* 收集目标关：统计某一轮 cleared 中与 goalColor 相同颜色的格数（仅用于显示动画） */
static int view_count_step_goal(const CascadeStep* s, int goalColor)
{
    int i, count = 0;
    for (i = 0; i < s->clearedCount; i++) {
        Pos p = s->cleared[i];
        if (board_in_bounds(p.r, p.c) &&
            (int)s->before.cells[p.r][p.c].color == goalColor) {
            count++;
        }
    }
    return count;
}

static void load_anim_step(GameView* v)
{
    const TurnReport* rep = controller_last_report(v->ctrl);
    const CascadeStep* s;
    if (!rep || v->animStep < 0 || v->animStep >= rep->stepCount) return;
    s = &rep->steps[v->animStep];
    v->curBefore = s->before;
    v->curAfter = s->after;
    v->curClearedCount = s->clearedCount;
    if (v->curClearedCount > MAX_CELLS) v->curClearedCount = MAX_CELLS;
    if (v->curClearedCount > 0) {
        memcpy(v->curCleared, s->cleared, sizeof(Pos) * (size_t)v->curClearedCount);
    }
    v->curSpawnCount = s->spawnCount;
    if (v->curSpawnCount > MAX_CELLS) v->curSpawnCount = MAX_CELLS;
    if (v->curSpawnCount > 0) {
        memcpy(v->curSpawns, s->spawns, sizeof(Pos) * (size_t)v->curSpawnCount);
    }
    v->curCombo = s->combo;

    /* 本轮得分与金色飘字起点：
       分数关取本轮清除格重心；收集关取本轮清除的紫色目标石重心 */
    v->curStepScore = s->score;
    {
        HudState h = controller_hud(v->ctrl);
        double sumR = 0.0, sumC = 0.0;
        int i, used = 0;
        v->curStepGoalGain = (h.goalCount > 0) ? view_count_step_goal(s, h.goalColor) : 0;
        for (i = 0; i < v->curClearedCount; i++) {
            Pos p = v->curCleared[i];
            if (h.goalCount > 0 &&
                (int)s->before.cells[p.r][p.c].color != h.goalColor) {
                continue;
            }
            sumR += p.r;
            sumC += p.c;
            used++;
        }
        if (used > 0) {
            v->flyStartX = BOARD_X + (sumC / (double)used + 0.5) * CELL_SIZE;
            v->flyStartY = BOARD_Y + (sumR / (double)used + 0.5) * CELL_SIZE - 12.0;
        } else {
            v->flyStartX = BOARD_X + BOARD_PIX / 2.0;
            v->flyStartY = BOARD_Y + BOARD_PIX / 2.0;
        }
        if (v->flyStartX < BOARD_X + 40) v->flyStartX = BOARD_X + 40;
        if (v->flyStartX > BOARD_X + BOARD_PIX - 40) v->flyStartX = BOARD_X + BOARD_PIX - 40;
        if (v->flyStartY < BOARD_Y + 40) v->flyStartY = BOARD_Y + 40;
        if (v->flyStartY > BOARD_Y + BOARD_PIX - 40) v->flyStartY = BOARD_Y + BOARD_PIX - 40;
    }
}

static void sync_report_from_controller(GameView* v)
{
    const TurnReport* rep = controller_last_report(v->ctrl);
    ULONGLONG now = GetTickCount64();
    if (!rep) return;
    if (rep->kind == TURN_NONE) return;
    if (v->animMode != ANIM_NONE) return;

    v->hintValid = 0;
    v->animA = rep->a;
    v->animB = rep->b;
    v->swapBoard = rep->boardBefore;
    v->animStep = 0;
    v->animStepCount = 0;
    v->animStage = STAGE_SWAP;
    v->stageStart = now;
    /* 控制器已经一次性加了整回合总分/收集数；动画期间从回合前数值开始逐轮累加显示 */
    {
        HudState h = controller_hud(v->ctrl);
        v->animScoreShown = h.score - rep->gained;
        if (v->animScoreShown < 0) v->animScoreShown = 0;
        if (h.goalCount > 0 && rep->kind == TURN_DONE) {
            int i, totalGain = 0;
            for (i = 0; i < rep->stepCount; i++) {
                totalGain += view_count_step_goal(&rep->steps[i], h.goalColor);
            }
            v->animGoalShown = h.goalCollected - totalGain;
            if (v->animGoalShown < 0) v->animGoalShown = 0;
        } else {
            v->animGoalShown = 0;
        }
    }
    v->scoreFlashUntil = 0;

    if (rep->kind == TURN_INVALID_SWAP) {
        v->animMode = ANIM_INVALID;
        v->animStepCount = 0;
    } else {
        v->animMode = ANIM_TURN;
        v->animStepCount = rep->stepCount;
        if (v->animStepCount > MAX_ROUNDS) v->animStepCount = MAX_ROUNDS;
        if (v->animStepCount > 0) load_anim_step(v);
    }
}

/* 每帧推进动画；返回 1 表示仍在播放（需要重绘） */
static int update_animation(GameView* v)
{
    ULONGLONG now;

    if (v->animMode == ANIM_NONE) return 0;
    now = GetTickCount64();

    if (v->animMode == ANIM_INVALID) {
        if (now - v->stageStart >= (ULONGLONG)(DUR_SWAP * 2)) {
            finish_view_animation(v);
            return 0;
        }
        v->dirty = 1;
        return 1;
    }

    if (v->animStage == STAGE_SWAP) {
        if (now - v->stageStart >= (ULONGLONG)DUR_SWAP) {
            if (v->animStepCount <= 0) {
                finish_view_animation(v);
                return 0;
            }
            v->animStep = 0;
            load_anim_step(v);
            v->animStage = STAGE_CLEAR;
            v->stageStart = now;
            spawn_step_effects(v);
        }
        v->dirty = 1;
        return 1;
    }

    if (v->animStage == STAGE_CLEAR) {
        if (now - v->stageStart >= (ULONGLONG)DUR_CLEAR) {
            /* 金色飘字到达左上角：本轮得分/收集数计入显示值，对应 HUD 文字金色闪烁 0.3s */
            HudState h = controller_hud(v->ctrl);
            v->animScoreShown += v->curStepScore;
            if (h.goalCount > 0) {
                if (v->curStepGoalGain > 0) {
                    v->animGoalShown += v->curStepGoalGain;
                    v->scoreFlashUntil = now + 300;
                }
            } else {
                v->scoreFlashUntil = now + 300;
            }
            v->animStage = STAGE_FALL;
            v->stageStart = now;
        }
        v->dirty = 1;
        return 1;
    }

    /* STAGE_FALL */
    if (now - v->stageStart >= (ULONGLONG)DUR_FALL) {
        v->animStep++;
        if (v->animStep >= v->animStepCount) {
            finish_view_animation(v);
            return 0;
        }
        load_anim_step(v);
        v->animStage = STAGE_CLEAR;
        v->stageStart = now;
        spawn_step_effects(v);
    }
    v->dirty = 1;
    return 1;
}

/* ---------------- 鼠标交互（B-C2） ---------------- */

static void view_on_click(GameView* v, int x, int y)
{
    GameController* c;
    HudState hud;
    POINT pt;

    if (!v || !v->ctrl) return;
    v->clickFlash = 1;
    v->clickFlashUntil = GetTickCount64() + 130;
    v->dirty = 1;

    if (v->screen == SCREEN_MENU) {
        int hit = menu_hit_test(v, x, y);
        if (hit == BTN_MENU_START) {
            v->levelPage = 0;
            v->pendingLevel = -1;
            v->screen = SCREEN_LEVEL_SELECT;
            v->dirty = 1;
        } else if (hit == BTN_MENU_RULES) {
            v->screen = SCREEN_RULES;
            v->dirty = 1;
        } else if (hit == BTN_MENU_EXIT) {
            if (v->hwnd) PostMessageW(v->hwnd, WM_CLOSE, 0, 0);
        }
        return;
    }
    if (v->screen == SCREEN_RULES) {
        int hit = rules_hit_test(v, x, y);
        if (hit == BTN_RULES_BACK) {
            v->screen = SCREEN_MENU;
            v->dirty = 1;
        }
        return;
    }
    if (v->screen == SCREEN_LEVEL_SELECT) {
        if (v->pendingLevel >= 0) {
            POINT p;
            p.x = x;
            p.y = y;
            if (PtInRect(&kBtnPopupStart, p)) {
                int idx = v->pendingLevel;
                v->pendingLevel = -1;
                v->popupStart = 0;
                if (idx >= 0 && idx < v->levelCount) {
                    controller_start_level(v->ctrl, idx);
                    clear_transient(v);
                    v->screen = SCREEN_GAME;
                }
                v->dirty = 1;
            } else if (x < POPUP_X || x >= POPUP_X + POPUP_W ||
                       y < POPUP_Y || y >= POPUP_Y + POPUP_H) {
                v->pendingLevel = -1;   /* 点击弹窗外部关闭 */
                v->popupStart = 0;
                v->dirty = 1;
            }
            return;
        }
        {
            int hit = select_hit_test(v, x, y);
            if (hit == BTN_SELECT_BACK) {
                v->screen = SCREEN_MENU;
                v->dirty = 1;
            } else if (hit == BTN_PAGE_PREV) {
                if (v->levelPage > 0) v->levelPage--;
                v->dirty = 1;
            } else if (hit == BTN_PAGE_NEXT) {
                if (v->levelPage + 1 < level_page_count(v)) v->levelPage++;
                v->dirty = 1;
            } else if (hit >= BTN_LEVEL_BASE) {
                int idx = hit - BTN_LEVEL_BASE;
                if (idx >= 0 && idx < v->levelCount) {
                    v->pendingLevel = idx;   /* 先弹出任务确认窗 */
                    v->popupStart = GetTickCount64();
                    v->dirty = 1;
                }
            }
        }
        return;
    }

    if (v->animMode != ANIM_NONE) return;   /* 动画期间忽略点击 */

    c = v->ctrl;
    hud = controller_hud(c);
    pt.x = x;
    pt.y = y;

    if (hud.phase == PHASE_LEVEL_CLEAR || hud.phase == PHASE_GAME_OVER) {
        if (PtInRect(&kOverlayBtnBack, pt)) {
            v->screen = SCREEN_LEVEL_SELECT;
            v->pendingLevel = -1;
            clear_transient(v);
            v->dirty = 1;
        } else if (PtInRect(&kOverlayBtnRestart, pt)) {
            controller_restart_level(c);
            clear_transient(v);
            v->dirty = 1;
        } else if (hud.phase == PHASE_LEVEL_CLEAR && !is_last_level(v, &hud) &&
                   PtInRect(&kOverlayBtnNext, pt)) {
            controller_next_level(c);
            clear_transient(v);
            v->dirty = 1;
        }
        return;
    }
    if (hud.phase != PHASE_IDLE) return;

    /* 三个功能按钮 */
    if (PtInRect(&kBtnUndo, pt)) {
        int hadUndo;
        controller_undo(c);
        clear_transient(v);
        {
            HudState after = controller_hud(c);
            hadUndo = (after.score != hud.score || after.movesLeft != hud.movesLeft);
        }
        set_status(v, hadUndo ? L"已撤销上一步" : L"没有可撤销的步骤", 1800);
        v->dirty = 1;
        return;
    }
    if (PtInRect(&kBtnHint, pt)) {
        Pos a, b;
        a.r = -1; a.c = -1;
        b.r = -1; b.c = -1;
        if (controller_hint(c, &a, &b)) {
            v->hintA = a;
            v->hintB = b;
            v->hintValid = 1;
            v->hintUntil = GetTickCount64() + 4000;
            v->statusText[0] = L'\0';
        } else {
            v->hintValid = 0;
            set_status(v, L"没有可行的交换", 2200);
        }
        v->dirty = 1;
        return;
    }
    if (PtInRect(&kBtnRestart, pt)) {
        controller_restart_level(c);
        clear_transient(v);
        v->dirty = 1;
        return;
    }
    if (PtInRect(&kBtnGameBack, pt)) {
        v->screen = SCREEN_LEVEL_SELECT;
        clear_transient(v);
        v->dirty = 1;
        return;
    }

    /* 棋盘点击：像素 -> 格（A-C1） */
    {
        Pos p = view_pixel_to_cell(x, y, BOARD_X, BOARD_Y, CELL_SIZE);
        if (p.r < 0 || p.c < 0) return;
        v->hintValid = 0;
        controller_select_cell(c, p);
        sync_report_from_controller(v);
        v->dirty = 1;
    }
}

/* ---------------- 窗口过程与生命周期 ---------------- */

static LRESULT CALLBACK view_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    GameView* v = (GameView*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lParam;
        v = (GameView*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)v);
        if (v) v->hwnd = hwnd;
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (v && v->memDC) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            BitBlt(hdc, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
                   v->memDC, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (v) {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (x != v->mouseX || y != v->mouseY) {
                v->mouseX = x;
                v->mouseY = y;
                v->dirty = 1;
            }
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (v) {
            v->mouseX = GET_X_LPARAM(lParam);
            v->mouseY = GET_Y_LPARAM(lParam);
            view_on_click(v, v->mouseX, v->mouseY);
        }
        return 0;
    case WM_KEYDOWN:
        if (v && wParam == VK_ESCAPE) {
            if (v->screen == SCREEN_GAME) {
                v->screen = SCREEN_LEVEL_SELECT;
                v->pendingLevel = -1;
                clear_transient(v);
                v->dirty = 1;
            } else if (v->screen == SCREEN_LEVEL_SELECT) {
                if (v->pendingLevel >= 0) {
                    v->pendingLevel = -1;
                    v->popupStart = 0;
                } else {
                    v->screen = SCREEN_MENU;
                }
                v->dirty = 1;
            } else if (v->screen == SCREEN_RULES) {
                v->screen = SCREEN_MENU;
                v->dirty = 1;
            }
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (v) v->hwnd = NULL;
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

static HFONT make_font(int height, int weight)
{
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                       L"Microsoft YaHei");
}

static void destroy_resources(GameView* v)
{
    int i;
    if (!v) return;
    if (v->memDC) {
        if (v->oldBmp) SelectObject(v->memDC, v->oldBmp);
        if (v->memBmp) DeleteObject(v->memBmp);
        DeleteDC(v->memDC);
        v->memDC = NULL;
        v->memBmp = NULL;
        v->oldBmp = NULL;
    }
    if (v->fontTitle) DeleteObject(v->fontTitle);
    if (v->fontNormal) DeleteObject(v->fontNormal);
    if (v->fontSmall) DeleteObject(v->fontSmall);
    if (v->fontButton) DeleteObject(v->fontButton);
    if (v->fontBig) DeleteObject(v->fontBig);
    if (v->fontHuge) DeleteObject(v->fontHuge);
    for (i = 0; i < 5; i++) {
        if (v->gemPen[i]) DeleteObject(v->gemPen[i]);
        if (v->gemBrush[i]) DeleteObject(v->gemBrush[i]);
        if (v->gemLightBrush[i]) DeleteObject(v->gemLightBrush[i]);
    }
    if (v->fx) {
        effect_destroy(v->fx);
        v->fx = NULL;
    }
    gem_render_shutdown();
    gfx_shutdown();
}

GameView* view_create(GameController* controller, const LevelConfig* levels, int levelCount)
{
    GameView* v;
    HDC screen;
    WNDCLASSEXW wc;
    RECT rc;
    DWORD style;
    static const wchar_t* kClassName = L"GemCrusherViewWnd";

    if (!controller) return NULL;
    v = (GameView*)calloc(1, sizeof(GameView));
    if (!v) return NULL;
    v->ctrl = controller;
    v->levels = levels;
    v->levelCount = (levels && levelCount > 0) ? levelCount : 0;
    v->levelPage = 0;
    v->pendingLevel = -1;
    v->screen = SCREEN_MENU;
    v->mouseX = -1;
    v->mouseY = -1;
    v->hintA.r = -1; v->hintA.c = -1;
    v->hintB.r = -1; v->hintB.c = -1;
    v->dirty = 1;

    screen = GetDC(NULL);
    v->memDC = CreateCompatibleDC(screen);
    v->memBmp = CreateCompatibleBitmap(screen, WIN_W, WIN_H);
    ReleaseDC(NULL, screen);
    if (!v->memDC || !v->memBmp) {
        destroy_resources(v);
        free(v);
        return NULL;
    }
    v->oldBmp = (HBITMAP)SelectObject(v->memDC, v->memBmp);

    v->fontTitle  = make_font(26, FW_BOLD);
    v->fontNormal = make_font(20, FW_NORMAL);
    v->fontSmall  = make_font(16, FW_NORMAL);
    v->fontButton = make_font(22, FW_BOLD);
    v->fontBig    = make_font(46, FW_BOLD);
    v->fontHuge   = make_font(50, FW_BOLD);
    gfx_register_fonts(v->fontTitle, v->fontNormal, v->fontSmall,
                       v->fontButton, v->fontBig, v->fontHuge);

    if (!gfx_init()) {
        destroy_resources(v);
        free(v);
        return NULL;
    }
    gem_render_init();
    v->fx = effect_create();
    if (!v->fx) {
        destroy_resources(v);
        free(v);
        return NULL;
    }

    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = view_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        destroy_resources(v);
        free(v);
        return NULL;
    }

    style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    rc.left = 0;
    rc.top = 0;
    rc.right = WIN_W;
    rc.bottom = WIN_H;
    AdjustWindowRectEx(&rc, style, FALSE, 0);

    v->hwnd = CreateWindowExW(0, kClassName, L"宝石消消乐",
                              style, CW_USEDEFAULT, CW_USEDEFAULT,
                              rc.right - rc.left, rc.bottom - rc.top,
                              NULL, NULL, wc.hInstance, v);
    if (!v->hwnd) {
        destroy_resources(v);
        free(v);
        return NULL;
    }

    view_render(v);     /* 先画出首帧，WM_PAINT 时后台缓冲已有效 */
    return v;
}

void view_destroy(GameView* v)
{
    if (!v) return;
    if (v->hwnd) {
        DestroyWindow(v->hwnd);
        v->hwnd = NULL;
    }
    destroy_resources(v);
    free(v);
}

static int board_has_rainbow(GameView* v)
{
    const BoardModel* b;
    int r, c;
    if (!v || !v->ctrl) return 0;
    b = controller_board(v->ctrl);
    if (!b) return 0;
    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            if (b->grid[r][c].special == SPECIAL_RAINBOW) return 1;
        }
    }
    return 0;
}

int view_run(GameView* v)
{
    MSG msg;
    int quitCode = 0;
    ULONGLONG lastRainbowAnim = 0;
    ULONGLONG lastPopupAnim = 0;

    if (!v || !v->hwnd) return 1;

    ShowWindow(v->hwnd, SW_SHOW);
    UpdateWindow(v->hwnd);
    v->running = 1;

    while (v->running) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                v->running = 0;
                quitCode = (int)msg.wParam;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!v->running) break;

        {
            ULONGLONG now = GetTickCount64();
            int animating = update_animation(v);
            int fxActive = v->fx ? effect_active(v->fx) : 0;
            int overlayAnim = (v->overlayShown && v->overlayStart &&
                               now < v->overlayStart + 2200);
            int rainbowAnim = 0;
            int popupAnim = 0;
            if (v->screen == SCREEN_GAME && now - lastRainbowAnim >= 90 &&
                board_has_rainbow(v)) {
                lastRainbowAnim = now;
                rainbowAnim = 1;
            }
            if (v->screen == SCREEN_LEVEL_SELECT && v->pendingLevel >= 0) {
                if (v->popupStart && now < v->popupStart + 760) popupAnim = 1;
                if (v->hover == BTN_POPUP_START && now - lastPopupAnim >= 30) {
                    lastPopupAnim = now;
                    popupAnim = 1;
                }
            }
            if (animating || fxActive || overlayAnim || rainbowAnim || popupAnim) v->dirty = 1;
            if (v->dirty) {
                view_render(v);
                view_present(v);
            }
            if (animating || fxActive || overlayAnim || popupAnim) Sleep(14);
            else Sleep(8);
        }
    }
    return quitCode;
}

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
#include "gem/BoardModel.h"
#include "gem/GameController.h"
#include "gem/Types.h"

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
    SHAPE_SQUARE,       /* 绿方 */
    SHAPE_TRIANGLE,     /* 黄三角 */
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
    SHAPE_CIRCLE, SHAPE_SQUARE, SHAPE_TRIANGLE, SHAPE_DIAMOND, SHAPE_HEXAGON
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
    RECT rc;
    HGDIOBJ oldFont = NULL;
    rc.left = x;
    rc.top = y;
    rc.right = x + w;
    rc.bottom = y + h;
    if (font) oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &rc, flags);
    if (oldFont) SelectObject(dc, oldFont);
}

static void fill_round_rect(HDC dc, int x1, int y1, int x2, int y2, int radius,
                            COLORREF fill, COLORREF border, int borderWidth)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, borderWidth, border);
    HGDIOBJ oldB = SelectObject(dc, br);
    HGDIOBJ oldP = SelectObject(dc, pen);
    RoundRect(dc, x1, y1, x2, y2, radius, radius);
    SelectObject(dc, oldB);
    SelectObject(dc, oldP);
    DeleteObject(br);
    DeleteObject(pen);
}

static void fill_solid_rect(HDC dc, const RECT* rc, COLORREF color)
{
    HBRUSH br = CreateSolidBrush(color);
    FillRect(dc, rc, br);
    DeleteObject(br);
}

static void draw_cell_frame(HDC dc, int r, int c, COLORREF color, int width, int inset)
{
    int x1 = BOARD_X + c * CELL_SIZE + inset;
    int y1 = BOARD_Y + r * CELL_SIZE + inset;
    int x2 = BOARD_X + (c + 1) * CELL_SIZE - inset;
    int y2 = BOARD_Y + (r + 1) * CELL_SIZE - inset;
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HGDIOBJ oldP = SelectObject(dc, pen);
    HGDIOBJ oldB = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, x1, y1, x2, y2, 8, 8);
    SelectObject(dc, oldP);
    SelectObject(dc, oldB);
    DeleteObject(pen);
}

/* ---------------- 宝石与特殊标记绘制 ---------------- */

static void draw_shape_polygon(HDC dc, GemShape shape, double cx, double cy, double r)
{
    POINT pts[6];
    int i;
    switch (shape) {
    case SHAPE_CIRCLE:
        Ellipse(dc, (int)(cx - r + 0.5), (int)(cy - r + 0.5),
                (int)(cx + r + 0.5), (int)(cy + r + 0.5));
        break;
    case SHAPE_SQUARE: {
        double s = r * 0.88;
        Rectangle(dc, (int)(cx - s + 0.5), (int)(cy - s + 0.5),
                  (int)(cx + s + 0.5), (int)(cy + s + 0.5));
        break;
    }
    case SHAPE_TRIANGLE:
        pts[0].x = (LONG)(cx + 0.5);
        pts[0].y = (LONG)(cy - r * 1.05 + 0.5);
        pts[1].x = (LONG)(cx - r * 1.02 + 0.5);
        pts[1].y = (LONG)(cy + r * 0.86 + 0.5);
        pts[2].x = (LONG)(cx + r * 1.02 + 0.5);
        pts[2].y = (LONG)(cy + r * 0.86 + 0.5);
        Polygon(dc, pts, 3);
        break;
    case SHAPE_DIAMOND:
        pts[0].x = (LONG)(cx + 0.5);
        pts[0].y = (LONG)(cy - r * 1.12 + 0.5);
        pts[1].x = (LONG)(cx + r * 1.08 + 0.5);
        pts[1].y = (LONG)(cy + 0.5);
        pts[2].x = (LONG)(cx + 0.5);
        pts[2].y = (LONG)(cy + r * 1.12 + 0.5);
        pts[3].x = (LONG)(cx - r * 1.08 + 0.5);
        pts[3].y = (LONG)(cy + 0.5);
        Polygon(dc, pts, 4);
        break;
    case SHAPE_HEXAGON:
        for (i = 0; i < 6; i++) {
            pts[i].x = (LONG)(cx + kHexPts[i][0] * r * 1.06 + 0.5);
            pts[i].y = (LONG)(cy + kHexPts[i][1] * r * 1.06 + 0.5);
        }
        Polygon(dc, pts, 6);
        break;
    default:
        break;
    }
}

static void draw_arrow_marker(HDC dc, double cx, double cy, double r,
                              int horizontal, COLORREF white, COLORREF dark)
{
    double len = r * 0.95;
    double wing = r * 0.42;
    double shaft = len * 0.62;
    HPEN thickDark = CreatePen(PS_SOLID, 6, dark);
    HPEN thinWhite = CreatePen(PS_SOLID, 3, white);
    HPEN outline = CreatePen(PS_SOLID, 2, dark);
    HBRUSH whiteBr = CreateSolidBrush(white);
    HGDIOBJ oldP = SelectObject(dc, thickDark);
    HGDIOBJ oldB = SelectObject(dc, whiteBr);
    POINT pts[3];

    if (horizontal) {
        SelectObject(dc, thickDark);
        MoveToEx(dc, (int)(cx - shaft), (int)cy, NULL);
        LineTo(dc, (int)(cx + shaft) + 1, (int)cy);
        SelectObject(dc, thinWhite);
        MoveToEx(dc, (int)(cx - shaft), (int)cy, NULL);
        LineTo(dc, (int)(cx + shaft) + 1, (int)cy);

        SelectObject(dc, outline);
        pts[0].x = (LONG)(cx - len); pts[0].y = (LONG)cy;
        pts[1].x = (LONG)(cx - len + wing); pts[1].y = (LONG)(cy - wing * 0.72);
        pts[2].x = (LONG)(cx - len + wing); pts[2].y = (LONG)(cy + wing * 0.72);
        Polygon(dc, pts, 3);

        pts[0].x = (LONG)(cx + len); pts[0].y = (LONG)cy;
        pts[1].x = (LONG)(cx + len - wing); pts[1].y = (LONG)(cy - wing * 0.72);
        pts[2].x = (LONG)(cx + len - wing); pts[2].y = (LONG)(cy + wing * 0.72);
        Polygon(dc, pts, 3);
    } else {
        SelectObject(dc, thickDark);
        MoveToEx(dc, (int)cx, (int)(cy - shaft), NULL);
        LineTo(dc, (int)cx, (int)(cy + shaft) + 1);
        SelectObject(dc, thinWhite);
        MoveToEx(dc, (int)cx, (int)(cy - shaft), NULL);
        LineTo(dc, (int)cx, (int)(cy + shaft) + 1);

        SelectObject(dc, outline);
        pts[0].x = (LONG)cx; pts[0].y = (LONG)(cy - len);
        pts[1].x = (LONG)(cx - wing * 0.72); pts[1].y = (LONG)(cy - len + wing);
        pts[2].x = (LONG)(cx + wing * 0.72); pts[2].y = (LONG)(cy - len + wing);
        Polygon(dc, pts, 3);

        pts[0].x = (LONG)cx; pts[0].y = (LONG)(cy + len);
        pts[1].x = (LONG)(cx - wing * 0.72); pts[1].y = (LONG)(cy + len - wing);
        pts[2].x = (LONG)(cx + wing * 0.72); pts[2].y = (LONG)(cy + len - wing);
        Polygon(dc, pts, 3);
    }

    SelectObject(dc, oldP);
    SelectObject(dc, oldB);
    DeleteObject(thickDark);
    DeleteObject(thinWhite);
    DeleteObject(outline);
    DeleteObject(whiteBr);
}

static void draw_star_marker(HDC dc, double cx, double cy, double r,
                             COLORREF gold, COLORREF dark)
{
    POINT pts[10];
    int i;
    HPEN pen = CreatePen(PS_SOLID, 2, dark);
    HBRUSH br = CreateSolidBrush(gold);
    HGDIOBJ oldP = SelectObject(dc, pen);
    HGDIOBJ oldB = SelectObject(dc, br);
    for (i = 0; i < 10; i++) {
        double rr = (i % 2 == 0) ? r * 0.95 : r * 0.42;
        pts[i].x = (LONG)(cx + kStarPts[i][0] * rr + 0.5);
        pts[i].y = (LONG)(cy + kStarPts[i][1] * rr + 0.5);
    }
    Polygon(dc, pts, 10);
    SelectObject(dc, oldP);
    SelectObject(dc, oldB);
    DeleteObject(pen);
    DeleteObject(br);
}

static void draw_rainbow_marker(HDC dc, double cx, double cy, double r,
                                double alpha, COLORREF bg)
{
    int i;
    int x1 = (int)(cx - r * 0.98);
    int y1 = (int)(cy - r * 0.98);
    int x2 = (int)(cx + r * 0.98);
    int y2 = (int)(cy + r * 0.98);
    for (i = 0; i < 6; i++) {
        COLORREF col = blend_color(kRainbow[i], bg, alpha);
        HPEN pen = CreatePen(PS_SOLID, 4, col);
        HGDIOBJ oldP;
        double rr;
        int sx, sy, ex, ey;
        oldP = SelectObject(dc, pen);
        rr = r * 0.98;
        sx = (int)(cx + kRingPts[i][0] * rr);
        sy = (int)(cy - kRingPts[i][1] * rr);
        ex = (int)(cx + kRingPts[i + 1][0] * rr);
        ey = (int)(cy - kRingPts[i + 1][1] * rr);
        Arc(dc, x1, y1, x2, y2, sx, sy, ex, ey);
        SelectObject(dc, oldP);
        DeleteObject(pen);
    }
}

static void draw_marker(HDC dc, double cx, double cy, double r, Special sp,
                        double alpha, COLORREF bg)
{
    SpecialMark mark;
    COLORREF white, dark, gold;
    if ((int)sp < 0 || (int)sp > SPECIAL_RAINBOW) return;
    mark = kSpecialMark[(int)sp];
    if (mark == MARK_NONE) return;
    white = blend_color(RGB(255, 255, 255), bg, alpha);
    dark = blend_color(RGB(22, 24, 34), bg, alpha);
    gold = blend_color(RGB(255, 238, 140), bg, alpha);
    switch (mark) {
    case MARK_ARROW_H:
        draw_arrow_marker(dc, cx, cy, r, 1, white, dark);
        break;
    case MARK_ARROW_V:
        draw_arrow_marker(dc, cx, cy, r, 0, white, dark);
        break;
    case MARK_STAR:
        draw_star_marker(dc, cx, cy, r, gold, dark);
        break;
    case MARK_RAINBOW_RING:
        draw_rainbow_marker(dc, cx, cy, r, alpha, bg);
        break;
    default:
        break;
    }
}

static void draw_gem_ex(GameView* v, HDC dc, double cx, double cy, double scale,
                        Gem g, double alpha, COLORREF bg)
{
    int ci = (int)g.color;
    double eff = alpha * v->gemAlpha;
    double r;
    GemShape shape;
    HPEN pen;
    HBRUSH brush;
    HBRUSH lightBrush;
    HGDIOBJ oldP, oldB;
    int temp = 0;

    if (ci < 0 || ci >= 5) return;      /* GEM_EMPTY 或非法值不画 */
    if (eff <= 0.02) return;

    r = CELL_SIZE * 0.36 * scale;
    shape = kColorShape[ci];

    if (eff >= 0.999) {
        pen = v->gemPen[ci];
        brush = v->gemBrush[ci];
        lightBrush = v->gemLightBrush[ci];
    } else {
        pen = CreatePen(PS_SOLID, 2, blend_color(kGemEdge[ci], bg, eff));
        brush = CreateSolidBrush(blend_color(kGemFill[ci], bg, eff));
        lightBrush = CreateSolidBrush(blend_color(kGemLight[ci], bg, eff));
        temp = 1;
    }

    oldP = SelectObject(dc, pen);
    oldB = SelectObject(dc, brush);
    draw_shape_polygon(dc, shape, cx, cy, r);

    /* 高光小圆点 */
    SelectObject(dc, GetStockObject(NULL_PEN));
    SelectObject(dc, lightBrush);
    Ellipse(dc, (int)(cx - r * 0.48), (int)(cy - r * 0.52),
            (int)(cx - r * 0.16), (int)(cy - r * 0.22));

    SelectObject(dc, oldB);
    SelectObject(dc, oldP);
    if (temp) {
        DeleteObject(pen);
        DeleteObject(brush);
        DeleteObject(lightBrush);
    }

    if (g.special != SPECIAL_NONE) {
        draw_marker(dc, cx, cy, r, (Special)g.special, eff, bg);
    }
}

/* ---------------- 棋盘背景与内容渲染 ---------------- */

static void draw_board_background(GameView* v, HDC dc)
{
    int r, c;
    RECT outer;
    outer.left = BOARD_X - 6;
    outer.top = BOARD_Y - 6;
    outer.right = BOARD_X + BOARD_PIX + 6;
    outer.bottom = BOARD_Y + BOARD_PIX + 6;
    fill_round_rect(dc, outer.left, outer.top, outer.right, outer.bottom, 14,
                    dimmed(v, RGB(16, 20, 34)), dimmed(v, RGB(70, 84, 124)), 2);
    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            RECT cell;
            cell.left = BOARD_X + c * CELL_SIZE + 1;
            cell.top = BOARD_Y + r * CELL_SIZE + 1;
            cell.right = BOARD_X + (c + 1) * CELL_SIZE - 1;
            cell.bottom = BOARD_Y + (r + 1) * CELL_SIZE - 1;
            fill_solid_rect(dc, &cell, dimmed(v, cell_bg_color(r, c)));
        }
    }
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

    if (!b) return;

    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            draw_gem_ex(v, dc,
                        BOARD_X + (c + 0.5) * CELL_SIZE,
                        BOARD_Y + (r + 0.5) * CELL_SIZE,
                        1.0, b->grid[r][c], 1.0,
                        dimmed(v, cell_bg_color(r, c)));
        }
    }

    /* 选中高亮 */
    if (hud->selected.r >= 0 && hud->selected.r < BOARD_ROWS &&
        hud->selected.c >= 0 && hud->selected.c < BOARD_COLS) {
        draw_cell_frame(dc, hud->selected.r, hud->selected.c,
                        dimmed(v, RGB(255, 222, 90)), 4, 3);
    }

    /* 提示高亮（两格闪烁） */
    if (v->hintValid) {
        if (now >= v->hintUntil) {
            v->hintValid = 0;
        } else {
            COLORREF col = (((now / 280) % 2) == 0)
                         ? RGB(120, 245, 255) : RGB(60, 170, 200);
            if (v->hintA.r >= 0) draw_cell_frame(dc, v->hintA.r, v->hintA.c, dimmed(v, col), 4, 3);
            if (v->hintB.r >= 0) draw_cell_frame(dc, v->hintB.r, v->hintB.c, dimmed(v, col), 4, 3);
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
    COLORREF fill, border, txt;
    if (!enabled) {
        fill = dimmed(v, RGB(42, 46, 62));
        border = dimmed(v, RGB(60, 66, 86));
        txt = dimmed(v, RGB(108, 116, 138));
    } else if (overlayStyle) {
        fill = hover ? blend_color(RGB(255, 255, 255), accent, 0.22) : accent;
        border = blend_color(RGB(255, 255, 255), accent, 0.45);
        txt = RGB(255, 255, 255);
    } else {
        fill = hover ? dimmed(v, RGB(78, 104, 164)) : dimmed(v, RGB(58, 76, 120));
        border = dimmed(v, RGB(108, 138, 200));
        txt = dimmed(v, RGB(240, 245, 255));
    }
    fill_round_rect(dc, rc->left, rc->top, rc->right, rc->bottom, 12, fill, border, 2);
    draw_text(dc, v->fontButton, txt, label,
              rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_hud(GameView* v, HDC dc, const HudState* hud)
{
    wchar_t buf[128];
    int comboShow;
    double ratio;
    int barX = 28, barY = 54, barW = 744, barH = 20;
    int fillW;

    /* 顶栏底板 */
    fill_round_rect(dc, 12, 8, WIN_W - 12, 96, 14,
                    dimmed(v, RGB(34, 40, 62)), dimmed(v, RGB(58, 70, 105)), 2);

    /* 关卡 */
    wcopy(buf, 64, L"第 ");
    wappend_int(buf, 64, hud->level + 1);	//hud.level 是 0 基下标，显示时从第 1 关算起
    wappend(buf, 64, L" 关");
    draw_text(dc, v->fontTitle, dimmed(v, RGB(255, 236, 170)), buf,
              28, 14, 130, 32, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 分数 / 收集进度（拓展功能06） */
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
        ULONGLONG now = GetTickCount64();
        if (now < v->scoreFlashUntil) {
            scoreCol = (((now / 75) % 2) == 0) ? RGB(255, 214, 90) : RGB(255, 247, 210);
        }
        draw_text(dc, v->fontNormal, dimmed(v, scoreCol), buf,
                  164, 16, 240, 30, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    /* 剩余步数 */
    wcopy(buf, 96, L"剩余步数 ");
    wappend_int(buf, 96, hud->movesLeft);
    draw_text(dc, v->fontNormal,
              hud->movesLeft <= 3 ? dimmed(v, RGB(255, 130, 120)) : dimmed(v, RGB(232, 238, 250)),
              buf, 420, 16, 170, 30, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 连击 */
    comboShow = (v->animMode == ANIM_TURN && v->animStage != STAGE_SWAP && v->curCombo > 0)
              ? v->curCombo : 1;
    wcopy(buf, 64, L"连击 ×");
    wappend_int(buf, 64, comboShow);
    draw_text(dc, v->fontNormal,
              comboShow > 1 ? dimmed(v, RGB(255, 184, 84)) : dimmed(v, RGB(232, 238, 250)),
              buf, 604, 16, 166, 30, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 目标进度条 */
    fill_round_rect(dc, barX, barY, barX + barW, barY + barH, 8,
                    dimmed(v, RGB(24, 28, 44)), dimmed(v, RGB(76, 90, 130)), 1);
    if (hud->goalCount > 0) {
        ratio = (double)hud->goalCollected / (double)hud->goalCount;
    } else {
        ratio = (hud->target > 0) ? (double)hud->score / (double)hud->target : 0.0;
    }
    ratio = clamp01(ratio);
    fillW = (int)((barW - 4) * ratio + 0.5);
    if (fillW > 0) {
        COLORREF fillCol = (ratio >= 1.0) ? RGB(78, 202, 122) : RGB(72, 150, 240);
        RECT bar;
        bar.left = barX + 2;
        bar.top = barY + 2;
        bar.right = barX + 2 + fillW;
        bar.bottom = barY + barH - 2;
        fill_solid_rect(dc, &bar, dimmed(v, fillCol));
    }
}

static void draw_side_panel(GameView* v, HDC dc, const HudState* hud)
{
    wchar_t buf[96];
    int enabled = (hud->phase == PHASE_IDLE && v->animMode == ANIM_NONE);
    int comboShow = (v->animMode == ANIM_TURN && v->animStage != STAGE_SWAP && v->curCombo > 0)
                  ? v->curCombo : 1;
    ULONGLONG now = GetTickCount64();

    draw_button(v, dc, &kBtnUndo, L"撤销", enabled, v->hover == BTN_UNDO, 0, 0);
    draw_button(v, dc, &kBtnHint, L"提示", enabled, v->hover == BTN_HINT, 0, 0);
    draw_button(v, dc, &kBtnRestart, L"重开", enabled, v->hover == BTN_RESTART, 0, 0);

    /* 连击倍率卡片 */
    fill_round_rect(dc, PANEL_X, 326, PANEL_X + PANEL_W, 456, 14,
                    dimmed(v, RGB(32, 38, 58)), dimmed(v, RGB(56, 66, 98)), 2);
    draw_text(dc, v->fontSmall, dimmed(v, RGB(150, 162, 192)), L"连击倍率",
              PANEL_X, 336, PANEL_W, 24, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    wcopy(buf, 64, L"×");
    wappend_int(buf, 64, comboShow);
    draw_text(dc, v->fontBig,
              comboShow > 1 ? dimmed(v, RGB(255, 184, 84)) : dimmed(v, RGB(205, 214, 235)),
              buf, PANEL_X, 366, PANEL_W, 76, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 状态 / 操作说明卡片 */
    fill_round_rect(dc, PANEL_X, 470, PANEL_X + PANEL_W, 574, 14,
                    dimmed(v, RGB(32, 38, 58)), dimmed(v, RGB(56, 66, 98)), 2);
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
            draw_text(dc, v->fontSmall, dimmed(v, RGB(120, 225, 255)), spDesc,
                      PANEL_X + 8, 470, PANEL_W - 16, 104,
                      DT_CENTER | DT_VCENTER | DT_WORDBREAK);
            draw_button(v, dc, &kBtnGameBack, L"返回选关", enabled, v->hover == BTN_BACK, 0, 0);
            return;
        }
    }
    if (v->statusText[0] && now < v->statusUntil) {
        draw_text(dc, v->fontSmall, dimmed(v, RGB(255, 214, 120)), v->statusText,
                  PANEL_X + 8, 470, PANEL_W - 16, 104,
                  DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    } else if (v->hintValid && now < v->hintUntil) {
        draw_text(dc, v->fontSmall, dimmed(v, RGB(120, 245, 255)),
                  L"已高亮一组\n可交换的相邻宝石",
                  PANEL_X + 8, 470, PANEL_W - 16, 104,
                  DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    } else {
        draw_text(dc, v->fontSmall, dimmed(v, RGB(150, 162, 192)),
                  L"点击一颗宝石选中\n再点相邻宝石交换",
                  PANEL_X + 8, 470, PANEL_W - 16, 104,
                  DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    }

    draw_button(v, dc, &kBtnGameBack, L"返回选关", enabled, v->hover == BTN_BACK, 0, 0);
}

static void draw_overlay(GameView* v, HDC dc, const HudState* hud)
{
    wchar_t title[32];
    wchar_t sub[128];
    COLORREF accent;
    int clear = (hud->phase == PHASE_LEVEL_CLEAR);
    int canNext = clear && !is_last_level(v, hud);
    int stars = controller_stars(v->ctrl);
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
        accent = RGB(66, 190, 120);
    } else {
        wcopy(title, 32, L"挑战失败");
        if (hud->goalCount > 0) {
            wcopy(sub, 128, L"步数已用完，未完成收集目标");
        } else {
            wcopy(sub, 128, L"步数已用完，未达到目标分数");
        }
        accent = RGB(225, 95, 95);
    }

    /* 阴影与面板 */
    fill_round_rect(dc, OVERLAY_X + 8, OVERLAY_Y + 8,
                    OVERLAY_X + OVERLAY_W + 8, OVERLAY_Y + OVERLAY_H + 8, 18,
                    RGB(8, 10, 18), RGB(8, 10, 18), 1);
    fill_round_rect(dc, OVERLAY_X, OVERLAY_Y,
                    OVERLAY_X + OVERLAY_W, OVERLAY_Y + OVERLAY_H, 18,
                    RGB(36, 42, 66), accent, 3);

    draw_text(dc, v->fontHuge, clear ? RGB(255, 236, 170) : RGB(255, 170, 160),
              title, OVERLAY_X, OVERLAY_Y + 14, OVERLAY_W, 56,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontNormal, RGB(214, 222, 240),
              sub, OVERLAY_X + 12, OVERLAY_Y + 72, OVERLAY_W - 24, 36,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 拓展功能：结算星级（1~3星） */
    for (i = 0; i < 3; i++) {
        double cx = OVERLAY_X + OVERLAY_W / 2.0 + (i - 1) * 62.0;
        double cy = OVERLAY_Y + 150.0;
        if (i < stars) {
            draw_star_marker(dc, cx, cy, 22.0, RGB(255, 214, 90), RGB(120, 84, 18));
        } else {
            draw_star_marker(dc, cx, cy, 22.0, RGB(58, 64, 86), RGB(28, 32, 48));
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
    RECT full;
    full.left = 0;
    full.top = 0;
    full.right = WIN_W;
    full.bottom = WIN_H;
    fill_solid_rect(dc, &full, dimmed(v, RGB(24, 28, 44)));

    /* 中央底板 */
    fill_round_rect(dc, 110, 100, 690, 560, 24,
                    dimmed(v, RGB(32, 38, 58)), dimmed(v, RGB(70, 84, 124)), 2);

    draw_text(dc, v->fontHuge, dimmed(v, RGB(255, 236, 170)), L"宝石消消乐",
              0, 150, WIN_W, 84, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontNormal, dimmed(v, RGB(170, 182, 210)),
              L"8×8 三消 · 连锁得分 · 特殊宝石",
              0, 236, WIN_W, 34, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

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
        const wchar_t* name;
        const wchar_t* gen;
        const wchar_t* eff;
    } GalleryItem;
    static const GalleryItem kGallery[4] = {
        { GEM_RED,    SPECIAL_LINE_H,  L"行宝石",   L"生成：横向 4 连消除",          L"效果：清除所在整行" },
        { GEM_BLUE,   SPECIAL_LINE_V,  L"列宝石",   L"生成：纵向 4 连消除",          L"效果：清除所在整列" },
        { GEM_YELLOW, SPECIAL_BOMB,    L"炸弹宝石", L"生成：L / T 形交叉消除",       L"效果：清除周围 3×3" },
        { GEM_PURPLE, SPECIAL_RAINBOW, L"彩虹宝石", L"生成：5 颗及以上同色连线",     L"效果：清除同色连通宝石" }
    };
    RECT full;
    int i;
    const COLORREF cardFill = RGB(32, 38, 58);
    const COLORREF cardBorder = RGB(76, 90, 130);

    full.left = 0;
    full.top = 0;
    full.right = WIN_W;
    full.bottom = WIN_H;
    fill_solid_rect(dc, &full, dimmed(v, RGB(24, 28, 44)));

    draw_text(dc, v->fontBig, dimmed(v, RGB(255, 236, 170)), L"游戏规则",
              0, 22, WIN_W, 56, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    /* 基础规则卡片 */
    fill_round_rect(dc, 60, 92, 740, 222, 16, cardFill, cardBorder, 2);
    draw_text(dc, v->fontSmall, dimmed(v, RGB(214, 222, 240)),
              L"基础玩法：点击一颗宝石，再点相邻宝石交换；形成 3 颗及以上同色连线即可消除。",
              76, 100, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, dimmed(v, RGB(214, 222, 240)),
              L"连锁得分：连续消除会提升连击倍率，一次消除的宝石越多、得分越高。",
              76, 128, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, dimmed(v, RGB(214, 222, 240)),
              L"过关条件：在限定步数内达到目标分数，或收集足够的指定颜色宝石。",
              76, 156, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, dimmed(v, RGB(214, 222, 240)),
              L"组合与联动：相邻的行 / 列 / 炸弹宝石可交换触发组合；双彩虹交换清除全屏。",
              76, 184, 648, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 特殊宝石图鉴 */
    draw_text(dc, v->fontButton, dimmed(v, RGB(255, 236, 170)), L"特殊宝石图鉴",
              0, 228, WIN_W, 30, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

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

        fill_round_rect(dc, x1, y1, x2, y2, 14, cardFill, cardBorder, 2);
        draw_gem_ex(v, dc, x1 + 58, y1 + 63, 1.05, g, 1.0, cardFill);
        draw_text(dc, v->fontButton, dimmed(v, RGB(255, 242, 190)), kGallery[i].name,
                  x1 + 116, y1 + 12, 200, 30, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        draw_text(dc, v->fontSmall, dimmed(v, RGB(214, 222, 240)), kGallery[i].gen,
                  x1 + 116, y1 + 46, 204, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        draw_text(dc, v->fontSmall, dimmed(v, RGB(170, 182, 210)), kGallery[i].eff,
                  x1 + 116, y1 + 76, 204, 28, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    draw_button(v, dc, &kBtnRulesBack, L"返回主菜单", 1,
                v->hover == BTN_RULES_BACK, 0, 0);
}

/* 选关任务弹窗：本轮任务、限制步数，居中对齐，底部「开始游戏」按钮 */
static void draw_level_popup(GameView* v, HDC dc, int idx)
{
    const LevelConfig* lv;
    wchar_t nameBuf[64];
    wchar_t buf[128];
    const COLORREF accent = RGB(110, 170, 255);

    if (!v || idx < 0 || idx >= v->levelCount) return;
    lv = &v->levels[idx];
    if (lv->name && lv->name[0]) {
        MultiByteToWideChar(CP_UTF8, 0, lv->name, -1, nameBuf, 64);
        nameBuf[63] = L'\0';
    } else {
        wcopy(nameBuf, 64, L"关卡");
    }

    /* 阴影与面板 */
    fill_round_rect(dc, POPUP_X + 8, POPUP_Y + 8,
                    POPUP_X + POPUP_W + 8, POPUP_Y + POPUP_H + 8, 18,
                    RGB(8, 10, 18), RGB(8, 10, 18), 1);
    fill_round_rect(dc, POPUP_X, POPUP_Y,
                    POPUP_X + POPUP_W, POPUP_Y + POPUP_H, 18,
                    RGB(36, 42, 66), accent, 3);

    draw_text(dc, v->fontBig, RGB(255, 236, 170), nameBuf,
              POPUP_X, POPUP_Y + 10, POPUP_W, 54,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    draw_text(dc, v->fontSmall, RGB(150, 162, 192), L"本轮任务",
              POPUP_X, POPUP_Y + 72, POPUP_W, 24,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (lv->goalCount > 0) {
        wcopy(buf, 128, L"收集 ");
        wappend(buf, 128, goal_color_name(lv->goalColor));
        wappend(buf, 128, L" ");
        wappend_int(buf, 128, lv->goalCount);
        wappend(buf, 128, L" 颗");
    } else {
        wcopy(buf, 128, L"达到 ");
        wappend_int(buf, 128, lv->targetScore);
        wappend(buf, 128, L" 分");
    }
    draw_text(dc, v->fontNormal, RGB(232, 238, 250), buf,
              POPUP_X, POPUP_Y + 96, POPUP_W, 34,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    draw_text(dc, v->fontSmall, RGB(150, 162, 192), L"限制步数",
              POPUP_X, POPUP_Y + 136, POPUP_W, 24,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    wcopy(buf, 128, L"");
    wappend_int(buf, 128, lv->moves);
    wappend(buf, 128, L" 步");
    draw_text(dc, v->fontNormal, RGB(232, 238, 250), buf,
              POPUP_X, POPUP_Y + 160, POPUP_W, 34,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    draw_text(dc, v->fontSmall, RGB(150, 162, 192),
              L"星级按结算得分与目标分评定 1~3 星",
              POPUP_X, POPUP_Y + 200, POPUP_W, 24,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    draw_button(v, dc, &kBtnPopupStart, L"开始游戏", 1,
                v->hover == BTN_POPUP_START, 1, RGB(66, 190, 120));
}

static void draw_level_select(GameView* v, HDC dc)
{
    RECT full;
    wchar_t buf[64];
    int i;
    int pages = level_page_count(v);
    full.left = 0;
    full.top = 0;
    full.right = WIN_W;
    full.bottom = WIN_H;
    fill_solid_rect(dc, &full, dimmed(v, RGB(24, 28, 44)));

    if (v->levelPage >= pages) v->levelPage = pages - 1;
    if (v->levelPage < 0) v->levelPage = 0;

    draw_text(dc, v->fontBig, dimmed(v, RGB(255, 236, 170)), L"选择关卡",
              0, 54, WIN_W, 60, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    draw_text(dc, v->fontSmall, dimmed(v, RGB(150, 162, 192)),
              L"点击关卡卡片开始挑战",
              0, 112, WIN_W, 26, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (v->levelCount <= 0) {
        draw_text(dc, v->fontNormal, dimmed(v, RGB(180, 190, 214)),
                  L"暂无关卡",
                  0, 300, WIN_W, 40, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    for (i = 0; i < SELECT_PER_PAGE; i++) {
        RECT rc;
        int idx = v->levelPage * SELECT_PER_PAGE + i;
        const LevelConfig* lv;
        int hov;
        COLORREF fill, border, nameCol;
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
        fill = hov ? dimmed(v, RGB(62, 84, 138)) : dimmed(v, RGB(34, 40, 62));
        border = hov ? dimmed(v, RGB(255, 226, 140)) : dimmed(v, RGB(84, 100, 146));
        nameCol = hov ? dimmed(v, RGB(255, 242, 190)) : dimmed(v, RGB(255, 236, 170));
        fill_round_rect(dc, rc.left, rc.top, rc.right, rc.bottom, 16, fill, border, hov ? 3 : 2);
        draw_text(dc, v->fontButton, nameCol, nameBuf,
                  rc.left + 10, rc.top + 7, rc.right - rc.left - 20, 32,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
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
        draw_text(dc, v->fontSmall, dimmed(v, RGB(214, 222, 240)), buf,
                  rc.left + 8, rc.top + 42, rc.right - rc.left - 16, 26,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        wcopy(buf, 64, L"步数 ");
        wappend_int(buf, 64, lv->moves);
        wappend(buf, 64, L" 步");
        draw_text(dc, v->fontSmall, dimmed(v, RGB(170, 182, 210)), buf,
                  rc.left + 8, rc.top + 70, rc.right - rc.left - 16, 26,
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
    draw_text(dc, v->fontSmall, dimmed(v, RGB(150, 162, 192)), buf,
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
    double t, fly, tx, ty, cx, cy, scale;
    wchar_t buf[32];
    int fs;
    int value;
    HFONT font;
    HGDIOBJ oldFont;
    RECT rc, rcShadow;
    COLORREF gold = RGB(255, 214, 90);
    COLORREF shadow = RGB(48, 30, 8);
    HudState hud;

    if (!v || v->animMode != ANIM_TURN || v->animStage != STAGE_CLEAR) return;

    hud = controller_hud(v->ctrl);
    if (hud.goalCount > 0) {
        value = v->curStepGoalGain;
        tx = 252.0;                             /* 左上角收集进度文字位置 */
    } else {
        value = v->curStepScore;
        tx = 230.0;                             /* 左上角总分文字位置 */
    }
    if (value <= 0) return;
    ty = 31.0;

    now = GetTickCount64();
    elapsed = now - v->stageStart;
    t = clamp01((double)elapsed / (double)DUR_CLEAR);
    if (t < 0.25) {
        fly = 0.0;
    } else {
        fly = clamp01((t - 0.25) / 0.70);
        fly = fly * fly * (3.0 - 2.0 * fly);   /* 平滑起步与到达 */
    }

    cx = v->flyStartX + (tx - v->flyStartX) * fly;
    cy = v->flyStartY + (ty - v->flyStartY) * fly;
    scale = 1.0 - 0.55 * fly;                   /* 逐渐变小：1.0 → 0.45 */
    fs = (int)(42.0 * scale + 0.5);
    if (fs < 16) fs = 16;

    wcopy(buf, 32, L"+");
    wappend_int(buf, 32, value);

    font = CreateFontW(-fs, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");
    if (!font) return;
    oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    rc.left = (LONG)(cx - 120);
    rc.right = (LONG)(cx + 120);
    rc.top = (LONG)(cy - 34);
    rc.bottom = (LONG)(cy + 34);
    rcShadow = rc;
    rcShadow.left += 2;
    rcShadow.right += 2;
    rcShadow.top += 2;
    rcShadow.bottom += 2;
    SetTextColor(dc, shadow);
    DrawTextW(dc, buf, -1, &rcShadow, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(dc, gold);
    DrawTextW(dc, buf, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);
    DeleteObject(font);
}

static void view_render(GameView* v)
{
    HudState hud;
    HDC dc;
    int overlay;
    RECT full;

    if (!v || !v->memDC || !v->ctrl) return;
    dc = v->memDC;

    if (v->screen == SCREEN_MENU) {
        v->dim = 0.0;
        v->gemAlpha = 1.0;
        v->hover = menu_hit_test(v, v->mouseX, v->mouseY);
        draw_menu(v, dc);
        v->dirty = 0;
        return;
    }
    if (v->screen == SCREEN_RULES) {
        v->dim = 0.0;
        v->gemAlpha = 1.0;
        v->hover = rules_hit_test(v, v->mouseX, v->mouseY);
        draw_rules(v, dc);
        v->dirty = 0;
        return;
    }
    if (v->screen == SCREEN_LEVEL_SELECT) {
        v->gemAlpha = 1.0;
        if (v->pendingLevel >= v->levelCount) v->pendingLevel = -1;
        if (v->pendingLevel >= 0) {
            POINT pt;
            pt.x = v->mouseX;
            pt.y = v->mouseY;
            v->dim = 0.55;
            v->hover = PtInRect(&kBtnPopupStart, pt) ? BTN_POPUP_START : BTN_NONE;
            draw_level_select(v, dc);
            v->dim = 0.0;
            draw_level_popup(v, dc, v->pendingLevel);
        } else {
            v->dim = 0.0;
            v->hover = select_hit_test(v, v->mouseX, v->mouseY);
            draw_level_select(v, dc);
        }
        v->dirty = 0;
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
    if (v->hintValid && GetTickCount64() >= v->hintUntil) v->hintValid = 0;
    overlay = (hud.phase == PHASE_LEVEL_CLEAR || hud.phase == PHASE_GAME_OVER);

    v->hover = view_hit_test(v, v->mouseX, v->mouseY, &hud);

    /* 结算遮罩时把底层（棋盘、HUD）压暗 */
    v->dim = overlay ? 0.60 : 0.0;
    v->gemAlpha = overlay ? 0.32 : 1.0;

    full.left = 0;
    full.top = 0;
    full.right = WIN_W;
    full.bottom = WIN_H;
    fill_solid_rect(dc, &full, dimmed(v, RGB(24, 28, 44)));

    draw_hud(v, dc, &hud);
    draw_board_background(v, dc);
    render_board_content(v, dc, &hud);
    draw_side_panel(v, dc, &hud);
    if (v->animMode == ANIM_TURN && v->animStage == STAGE_CLEAR) {
        draw_score_fly(v, dc);
    }

    if (overlay) {
        v->dim = 0.0;
        v->gemAlpha = 1.0;
        draw_overlay(v, dc, &hud);
    }

    v->dirty = 0;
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
                if (idx >= 0 && idx < v->levelCount) {
                    controller_start_level(v->ctrl, idx);
                    clear_transient(v);
                    v->screen = SCREEN_GAME;
                }
                v->dirty = 1;
            } else if (x < POPUP_X || x >= POPUP_X + POPUP_W ||
                       y < POPUP_Y || y >= POPUP_Y + POPUP_H) {
                v->pendingLevel = -1;   /* 点击弹窗外部关闭 */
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
}

GameView* view_create(GameController* controller, const LevelConfig* levels, int levelCount)
{
    GameView* v;
    HDC screen;
    WNDCLASSEXW wc;
    RECT rc;
    DWORD style;
    int i;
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

    for (i = 0; i < 5; i++) {
        v->gemPen[i] = CreatePen(PS_SOLID, 2, kGemEdge[i]);
        v->gemBrush[i] = CreateSolidBrush(kGemFill[i]);
        v->gemLightBrush[i] = CreateSolidBrush(kGemLight[i]);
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

int view_run(GameView* v)
{
    MSG msg;
    int quitCode = 0;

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
            int animating = update_animation(v);
            if (animating) v->dirty = 1;
            if (v->dirty) {
                view_render(v);
                view_present(v);
            }
            if (animating) Sleep(14);
            else Sleep(8);
        }
    }
    return quitCode;
}

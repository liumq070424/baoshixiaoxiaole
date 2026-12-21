/* tests/test_controller.c —— 成员D：GameController 单元测试
   A-D5 基础用例 + B-D3 压力测试；只依赖公开接口，不碰控制器内部字段 */
#include "gem/GameController.h"
#include "gem/BoardModel.h"
#include "gem/MatchEngine.h"
#include "Test.h"
#include <string.h>

/* 构造坐标，避免在表达式里写复合字面量（与 test_board.c 的写法一致） */
static Pos ctrl_pos(int r, int c)
{
    Pos p;
    p.r = r;
    p.c = c;
    return p;
}

/* 用 board_load_dump 给控制器的棋盘摆盘。
   controller_board 返回只读指针，测试里强转回可写指针：
   棋盘本体在堆上、不是 const 对象，强转后改写是合法的 */
static void ctrl_set_board(GameController* c, const char* text)
{
    BoardModel* b = (BoardModel*)controller_board(c);
    TEST_ASSERT(board_load_dump(b, text) == 1);
}

/* 当前棋盘是否与快照逐格一致 */
static int ctrl_board_equals(const GameController* c, BoardState s)
{
    BoardState cur = board_snapshot(controller_board(c));
    return memcmp(&cur, &s, sizeof(BoardState)) == 0;
}

/* 数一数棋盘上有几个空格（GEM_EMPTY） */
static int ctrl_count_empty(const GameController* c)
{
    const BoardModel* b = controller_board(c);
    int empties = 0;
    for (int r = 0; r < BOARD_ROWS; r++) {
        for (int k = 0; k < BOARD_COLS; k++) {
            const Gem* g = board_at(b, r, k);
            if (g == NULL || g->color == GEM_EMPTY) {
                empties++;
            }
        }
    }
    return empties;
}

/* 注意 dump 的两位 token 是「颜色位在前、特殊位在后」：00=红色普通，10=绿色普通…… */

/* 斜纹盘面：颜色 = (r+c)%5，全是普通宝石，没有初始三连，也没有任何可行的交换 */
static const char* kNoMatchBoard =
    "00 10 20 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n"
    "30 40 00 10 20 30 40 00\n"
    "40 00 10 20 30 40 00 10\n"
    "00 10 20 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n";

/* 交叉盘面：交换 (2,2) 和 (2,1) 后，(2,2) 处形成「横 3 + 竖 3」的 L 形交叉（共 5 格） */
static const char* kCrossBoard =
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n"
    "20 00 10 00 00 30 40 10\n"
    "40 00 00 20 30 40 00 10\n"
    "00 10 00 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n"
    "30 40 00 10 20 30 40 00\n";

/* 左上角盘面：交换 (0,0) 和 (1,0) 后，第一行 (0,0)-(0,2) 形成三连 */
static const char* kCornerBoard =
    "10 00 00 40 00 10 20 30\n"
    "00 30 40 00 10 20 30 40\n"
    "30 40 00 10 20 30 40 00\n"
    "40 00 10 20 30 40 00 10\n"
    "00 10 20 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n"
    "30 40 00 10 20 30 40 00\n";

/* 右下边盘面：交换 (6,7) 和 (7,7) 后，最后一行 (7,5)-(7,7) 形成三连 */
static const char* kEdgeBoard =
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n"
    "30 40 00 10 20 30 40 00\n"
    "40 00 10 20 30 40 00 10\n"
    "00 10 20 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 00\n"
    "30 40 00 10 20 00 00 10\n";

/* ===== A-D5 用例 1：无效交换后棋盘、分数、步数完全不变 ===== */
static void test_invalid_swap(void)
{
    LevelConfig level = { "测试关", 1000, 10, 7u };
    GameController* c = controller_create(&level, 1);
    BoardState before;
    HudState h0, h1;
    Pos a, b;

    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }

    ctrl_set_board(c, kNoMatchBoard);
    before = board_snapshot(controller_board(c));
    h0 = controller_hud(c);
    a = ctrl_pos(0, 0);
    b = ctrl_pos(0, 1);

    TEST_ASSERT_EQ(0, controller_try_swap(c, a, b));

    h1 = controller_hud(c);
    TEST_ASSERT(ctrl_board_equals(c, before));              /* 棋盘逐格不变 */
    TEST_ASSERT_EQ(h0.score, h1.score);                     /* 分数不变 */
    TEST_ASSERT_EQ(h0.movesLeft, h1.movesLeft);             /* 步数不变 */
    TEST_ASSERT_EQ(PHASE_IDLE, h1.phase);                   /* 阶段仍为空闲 */
    TEST_ASSERT_EQ(TURN_INVALID_SWAP, controller_last_report(c)->kind);

    controller_destroy(c);
}

/* ===== A-D5 用例 2：交叉匹配只计一次分 ===== */
static void test_cross_match_counted_once(void)
{
    LevelConfig level = { "交叉", 1000000, 50, 7u };
    GameController* c = controller_create(&level, 1);
    const TurnReport* rep;

    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }

    ctrl_set_board(c, kCrossBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(2, 2), ctrl_pos(2, 1)));
    rep = controller_last_report(c);
    TEST_ASSERT_EQ(TURN_DONE, rep->kind);
    TEST_ASSERT(rep->stepCount >= 1);
    /* L 形交叉共 5 格并成 1 组：共享的拐角只算一次；生成炸弹的格保留，清除 4 格 */
    TEST_ASSERT_EQ(4, rep->steps[0].clearedCount);
    TEST_ASSERT_EQ(1, rep->steps[0].spawnCount);
    TEST_ASSERT_EQ(90, rep->steps[0].score);   /* 4×10×1 + 50×1 */
    TEST_ASSERT_EQ(1, rep->steps[0].combo);

    controller_destroy(c);
}

/* ===== A-D5 用例 3：连续级联后没有空格，总分等于各轮 score 之和 ===== */
static void test_cascade_no_empty_and_total(void)
{
    uint32_t seed;
    int found = 0;

    /* 从固定种子里挑一局能出多轮级联的（不依赖运气，循环本身是确定的） */
    for (seed = 1; seed <= 200 && !found; seed++) {
        LevelConfig level = { "级联", 1000000, 50, seed };
        GameController* c = controller_create(&level, 1);
        Pos a, b;

        if (c == NULL) {
            continue;
        }
        if (controller_hint(c, &a, &b)) {
            if (controller_try_swap(c, a, b) == 1) {
                const TurnReport* rep = controller_last_report(c);
                if (rep->stepCount >= 2) {
                    int i, sum = 0;
                    for (i = 0; i < rep->stepCount; i++) {
                        int expCombo = (i + 1) > 5 ? 5 : (i + 1);   /* 连击倍率：第1轮×1、第2轮×2……第5轮封顶×5 */
                        TEST_ASSERT_EQ(i + 1, rep->steps[i].round);
                        TEST_ASSERT_EQ(expCombo, rep->steps[i].combo);
                        sum += rep->steps[i].score;
                    }
                    TEST_ASSERT_EQ(sum, rep->gained);
                    TEST_ASSERT_EQ(sum, controller_hud(c).score);
                    TEST_ASSERT_EQ(0, ctrl_count_empty(c));
                    found = 1;
                }
            }
        }
        controller_destroy(c);
    }
    TEST_ASSERT(found == 1);
}

/* ===== A-D5 用例 4：四角和边格交换不越界 ===== */
static void test_boundary_swaps(void)
{
    LevelConfig level = { "边界", 1000000, 50, 7u };
    GameController* c;
    BoardState before;
    HudState h0;
    static const int kPairs[][4] = {
        {0, 0, 0, 1}, {0, 0, 1, 0}, {0, 7, 0, 6}, {0, 7, 1, 7},
        {7, 0, 7, 1}, {7, 0, 6, 0}, {7, 7, 7, 6}, {7, 7, 6, 7},
        {0, 3, 1, 3}, {7, 3, 6, 3}, {3, 0, 3, 1}, {3, 7, 3, 6}
    };
    int i;

    /* 1) 无解盘面上试遍四角、四边的相邻交换：全部返回 0，状态不变 */
    c = controller_create(&level, 1);
    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }
    ctrl_set_board(c, kNoMatchBoard);
    before = board_snapshot(controller_board(c));
    h0 = controller_hud(c);
    for (i = 0; i < 12; i++) {
        TEST_ASSERT_EQ(0, controller_try_swap(c,
            ctrl_pos(kPairs[i][0], kPairs[i][1]),
            ctrl_pos(kPairs[i][2], kPairs[i][3])));
    }
    TEST_ASSERT(ctrl_board_equals(c, before));
    TEST_ASSERT_EQ(h0.score, controller_hud(c).score);
    TEST_ASSERT_EQ(h0.movesLeft, controller_hud(c).movesLeft);
    TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
    controller_destroy(c);

    /* 2) 越界坐标：直接返回 0，不崩、状态不变 */
    c = controller_create(&level, 1);
    ctrl_set_board(c, kCornerBoard);
    before = board_snapshot(controller_board(c));
    TEST_ASSERT_EQ(0, controller_try_swap(c, ctrl_pos(-1, 0), ctrl_pos(0, 0)));
    TEST_ASSERT_EQ(0, controller_try_swap(c, ctrl_pos(7, 7), ctrl_pos(8, 7)));
    TEST_ASSERT_EQ(0, controller_try_swap(c, ctrl_pos(0, 8), ctrl_pos(0, 7)));
    TEST_ASSERT(ctrl_board_equals(c, before));
    TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
    controller_destroy(c);

    /* 3) 左上角合法交换：(0,0)-(1,0) → 第一行三连 */
    c = controller_create(&level, 1);
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    {
        const TurnReport* rep = controller_last_report(c);
        TEST_ASSERT_EQ(TURN_DONE, rep->kind);
        TEST_ASSERT_EQ(3, rep->steps[0].clearedCount);
        TEST_ASSERT_EQ(30, rep->steps[0].score);
        TEST_ASSERT_EQ(PHASE_ANIMATING, controller_hud(c).phase);
    }
    controller_destroy(c);

    /* 4) 右下边角合法交换：(6,7)-(7,7) → 最后一行三连 */
    c = controller_create(&level, 1);
    ctrl_set_board(c, kEdgeBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(6, 7), ctrl_pos(7, 7)));
    {
        const TurnReport* rep = controller_last_report(c);
        TEST_ASSERT_EQ(TURN_DONE, rep->kind);
        TEST_ASSERT_EQ(3, rep->steps[0].clearedCount);
        TEST_ASSERT_EQ(30, rep->steps[0].score);
        TEST_ASSERT_EQ(PHASE_ANIMATING, controller_hud(c).phase);
    }
    controller_destroy(c);
}

/* ===== A-D5 用例 5：撤销恢复棋盘、分数、步数 ===== */
static void test_undo_restores(void)
{
    LevelConfig level = { "撤销", 1000000, 10, 7u };
    GameController* c = controller_create(&level, 1);
    BoardState before;
    HudState h0, h1, h2;

    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }

    ctrl_set_board(c, kCornerBoard);
    before = board_snapshot(controller_board(c));
    h0 = controller_hud(c);

    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    TEST_ASSERT_EQ(PHASE_ANIMATING, controller_hud(c).phase);

    /* 动画中的撤销应被忽略 */
    controller_undo(c);
    TEST_ASSERT_EQ(PHASE_ANIMATING, controller_hud(c).phase);
    TEST_ASSERT_EQ(h0.movesLeft - 1, controller_hud(c).movesLeft);

    controller_finish_animation(c);
    h1 = controller_hud(c);
    TEST_ASSERT_EQ(PHASE_IDLE, h1.phase);
    TEST_ASSERT_EQ(h0.movesLeft - 1, h1.movesLeft);
    TEST_ASSERT(h1.score > h0.score);

    /* 撤销：棋盘、分数、步数回到交换前 */
    controller_undo(c);
    h2 = controller_hud(c);
    TEST_ASSERT(ctrl_board_equals(c, before));
    TEST_ASSERT_EQ(h0.score, h2.score);
    TEST_ASSERT_EQ(h0.movesLeft, h2.movesLeft);
    TEST_ASSERT_EQ(PHASE_IDLE, h2.phase);
    TEST_ASSERT_EQ(TURN_NONE, controller_last_report(c)->kind);

    /* 栈空再撤销：无副作用 */
    controller_undo(c);
    TEST_ASSERT(ctrl_board_equals(c, before));
    TEST_ASSERT_EQ(h0.score, controller_hud(c).score);
    TEST_ASSERT_EQ(h0.movesLeft, controller_hud(c).movesLeft);

    controller_destroy(c);
}

/* ===== A-D5 用例 6：过关 / 失败判定 ===== */
static void test_level_clear_and_game_over(void)
{
    LevelConfig level = { 0 };
    GameController* c;

    /* 步数未尽：即使已达到目标分也继续游戏（步数为 0 才结束关卡） */
    level.name = "继续"; level.targetScore = 10; level.moves = 5; level.seed = 7u;
    c = controller_create(&level, 1);
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    controller_finish_animation(c);
    TEST_ASSERT(controller_hud(c).score >= 10);
    TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
    TEST_ASSERT_EQ(TURN_NONE, controller_last_report(c)->kind);
    controller_destroy(c);

    /* 过关：目标分很小、只有 1 步，步数用完后达标 → 过关 */
    level.name = "过关"; level.targetScore = 10; level.moves = 1; level.seed = 7u;
    c = controller_create(&level, 1);
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    controller_finish_animation(c);
    TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
    TEST_ASSERT_EQ(TURN_NONE, controller_last_report(c)->kind);
    controller_destroy(c);

    /* 失败：目标分极大、只有 1 步，用完后未达标 */
    level.name = "失败"; level.targetScore = 1000000; level.moves = 1; level.seed = 7u;
    c = controller_create(&level, 1);
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    controller_finish_animation(c);
    TEST_ASSERT_EQ(PHASE_GAME_OVER, controller_hud(c).phase);
    controller_destroy(c);

    /* 临界：目标 10 分、1 步同一步达成——过关优先于失败 */
    level.name = "临界"; level.targetScore = 10; level.moves = 1; level.seed = 7u;
    c = controller_create(&level, 1);
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    controller_finish_animation(c);
    TEST_ASSERT_EQ(0, controller_hud(c).movesLeft);
    TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
    controller_destroy(c);
}

/* ===== A-D5 用例 7：关卡推进（next_level 仅在 LEVEL_CLEAR 生效） ===== */
static void test_next_level(void)
{
    LevelConfig levels[2] = {
        { "第一关", 10, 1, 7u },
        { "第二关", 10, 1, 9u }
    };
    GameController* c = controller_create(levels, 2);

    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }

    /* 非过关阶段：next_level 无效 */
    controller_next_level(c);
    TEST_ASSERT_EQ(0, controller_hud(c).level);

    /* 过关 → next_level 进入第二关，分数、步数复位 */
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    controller_finish_animation(c);
    TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);

    controller_next_level(c);
    TEST_ASSERT_EQ(1, controller_hud(c).level);
    TEST_ASSERT_EQ(0, controller_hud(c).score);
    TEST_ASSERT_EQ(1, controller_hud(c).movesLeft);
    TEST_ASSERT_EQ(10, controller_hud(c).target);
    TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
    TEST_ASSERT_EQ(TURN_NONE, controller_last_report(c)->kind);

    /* 换关后撤销栈已清空：撤销不起作用 */
    controller_undo(c);
    TEST_ASSERT_EQ(1, controller_hud(c).level);
    TEST_ASSERT_EQ(0, controller_hud(c).score);
    TEST_ASSERT_EQ(1, controller_hud(c).movesLeft);

    /* 最后一关过关后再 next_level 无效，停在第 2 关 */
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    controller_finish_animation(c);
    TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
    controller_next_level(c);
    TEST_ASSERT_EQ(1, controller_hud(c).level);
    TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);

    controller_destroy(c);
}

/* ===== A-D5 用例 8：提示接口 ===== */
static void test_hint(void)
{
    LevelConfig level = { "提示", 1000000, 50, 7u };
    GameController* c = controller_create(&level, 1);
    Pos a, b;
    BoardState before;

    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }

    /* 无解盘面：返回 0，且只读不动棋盘 */
    ctrl_set_board(c, kNoMatchBoard);
    before = board_snapshot(controller_board(c));
    TEST_ASSERT_EQ(0, controller_hint(c, &a, &b));
    TEST_ASSERT(ctrl_board_equals(c, before));

    /* 有解盘面：返回 1，a、b 相邻，且只读不动棋盘 */
    ctrl_set_board(c, kCornerBoard);
    before = board_snapshot(controller_board(c));
    TEST_ASSERT_EQ(1, controller_hint(c, &a, &b));
    TEST_ASSERT(board_are_adjacent(a, b));
    TEST_ASSERT(ctrl_board_equals(c, before));

    controller_destroy(c);
}

/* ===== A-D2 验收：三关数值、重开同 seed 盘面一致 ===== */
static void test_config_accessors_and_restart(void)
{
    LevelConfig levels[3] = {
        { "第1关", 800, 15, 20261201u },
        { "第2关", 1500, 20, 20261202u },
        { "第3关", 2500, 25, 20261203u }
    };
    LevelConfig big = { "重开关", 1000000, 15, 20261201u };
    GameController* c = controller_create(levels, 3);
    BoardState initial;
    HudState h;

    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }

    h = controller_hud(c);
    TEST_ASSERT_EQ(0, h.level);
    TEST_ASSERT_EQ(800, h.target);
    TEST_ASSERT_EQ(15, h.movesLeft);
    TEST_ASSERT_EQ(PHASE_IDLE, h.phase);
    TEST_ASSERT_EQ(-1, h.selected.r);
    TEST_ASSERT_EQ(-1, h.selected.c);
    controller_destroy(c);

    /* 重开：同 seed 盘面一致，分数/步数/报告复位 */
    c = controller_create(&big, 1);
    initial = board_snapshot(controller_board(c));
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    controller_finish_animation(c);
    controller_restart_level(c);
    h = controller_hud(c);
    TEST_ASSERT_EQ(0, h.score);
    TEST_ASSERT_EQ(15, h.movesLeft);
    TEST_ASSERT_EQ(PHASE_IDLE, h.phase);
    TEST_ASSERT_EQ(TURN_NONE, controller_last_report(c)->kind);
    TEST_ASSERT(ctrl_board_equals(c, initial));
    controller_destroy(c);
}

/* ===== A-D3 验收：select_cell 的 5 条规则 ===== */
static void test_select_cell_rules(void)
{
    LevelConfig level = { "选格", 1000000, 50, 7u };
    GameController* c = controller_create(&level, 1);
    BoardState before;
    HudState h;

    TEST_ASSERT(c != NULL);
    if (c == NULL) {
        return;
    }

    ctrl_set_board(c, kNoMatchBoard);
    before = board_snapshot(controller_board(c));

    /* 规则1：无选中时点盘内格 → 选中该格 */
    controller_select_cell(c, ctrl_pos(1, 2));
    h = controller_hud(c);
    TEST_ASSERT_EQ(1, h.selected.r);
    TEST_ASSERT_EQ(2, h.selected.c);

    /* 规则2：点同一格 → 取消选中 */
    controller_select_cell(c, ctrl_pos(1, 2));
    h = controller_hud(c);
    TEST_ASSERT_EQ(-1, h.selected.r);
    TEST_ASSERT_EQ(-1, h.selected.c);

    /* 规则4：点不相邻的另一格 → 改选它 */
    controller_select_cell(c, ctrl_pos(1, 2));
    controller_select_cell(c, ctrl_pos(4, 5));
    h = controller_hud(c);
    TEST_ASSERT_EQ(4, h.selected.r);
    TEST_ASSERT_EQ(5, h.selected.c);

    /* 规则5：越界格 → 忽略，状态不变 */
    controller_select_cell(c, ctrl_pos(-1, 0));
    controller_select_cell(c, ctrl_pos(8, 8));
    h = controller_hud(c);
    TEST_ASSERT_EQ(4, h.selected.r);
    TEST_ASSERT_EQ(5, h.selected.c);

    /* 规则3：点相邻格 → 尝试交换，之后清空选中（此盘非法交换，盘面不变） */
    controller_select_cell(c, ctrl_pos(4, 6));
    h = controller_hud(c);
    TEST_ASSERT_EQ(-1, h.selected.r);
    TEST_ASSERT_EQ(-1, h.selected.c);
    TEST_ASSERT_EQ(PHASE_IDLE, h.phase);
    TEST_ASSERT_EQ(0, h.score);
    TEST_ASSERT_EQ(50, h.movesLeft);
    TEST_ASSERT_EQ(TURN_INVALID_SWAP, controller_last_report(c)->kind);
    TEST_ASSERT(ctrl_board_equals(c, before));

    controller_destroy(c);
}

/* ===== B-D3：固定种子随机走 100 步压力测试 =====
   用测试自己的 LCG 选开局种子（局部变量，不碰棋盘 rng）；每步用 match_find_hint
   找合法交换 → try_swap → finish_animation，直到过关/失败或走满 100 步。
   断言：不崩、分数非负、棋盘无空格、步数只减 1、总分 = 各轮之和；
   失败时打印 seed/步数/交换坐标，方便最小复现。 */
static void test_stress_random_walk(void)
{
    uint32_t rng = 20261219u;   /* 测试自己的随机种子 */
    int round;

    for (round = 0; round < 5; round++) {   /* 换 5 个开局盘面各走最多 100 步 */
        uint32_t seed;
        LevelConfig lv = { 0 };
        GameController* c;
        int step;

        rng = rng * 1664525u + 1013904223u;
        seed = (rng >> 8) + 1u;

        lv.name = "压力测试";
        lv.targetScore = 1000000;   /* 目标很大：100 步内基本不会过关 */
        lv.moves = 100;
        lv.seed = seed;
        c = controller_create(&lv, 1);
        TEST_ASSERT(c != NULL);
        if (c == NULL) {
            return;
        }

        for (step = 1; step <= 100; step++) {
            Pos a, b;
            HudState h0 = controller_hud(c);
            const TurnReport* rep;
            int sum = 0, ok = 1, i;

            if (h0.phase != PHASE_IDLE) {   /* 已经过关/失败，提前结束这一盘 */
                break;
            }
            if (!match_find_hint(controller_board(c), &a, &b)) {
                break;   /* 没有可行交换：这一盘提前结束 */
            }
            if (controller_try_swap(c, a, b) != 1) {
                printf("  复现: seed=%u 第 %d 步 hint=(%d,%d)-(%d,%d)\n",
                       seed, step, a.r, a.c, b.r, b.c);
                TEST_ASSERT(0);
                break;
            }

            rep = controller_last_report(c);
            if (rep->kind != TURN_DONE) ok = 0;
            if (rep->stepCount < 1 || rep->stepCount > MAX_ROUNDS) ok = 0;
            for (i = 0; i < rep->stepCount; i++) {
                sum += rep->steps[i].score;
            }
            if (sum != rep->gained) ok = 0;
            if (ctrl_count_empty(c) != 0) ok = 0;   /* 级联结束后盘面没有空格 */
            {
                HudState h1 = controller_hud(c);
                if (h1.score < 0 || h1.score < h0.score) ok = 0;   /* 分数非负且不降 */
                if (h1.movesLeft != h0.movesLeft - 1) ok = 0;      /* 步数只减 1 */
            }
            if (!ok) {
                printf("  复现: seed=%u 第 %d 步 hint=(%d,%d)-(%d,%d)\n",
                       seed, step, a.r, a.c, b.r, b.c);
            }
            TEST_ASSERT(ok == 1);

            controller_finish_animation(c);
        }
        controller_destroy(c);
    }
}

/* ===== 拓展功能：积分与星级结算 ===== */
static void test_extension_stars(void)
{
    const int targets[] = { 0, -5 };
    int i, S;
    LevelConfig lv = { 0 };

    /* 先用一次相同的合法交换拿到确定的得分 S */
    lv.name = "星级基准"; lv.targetScore = 1000000; lv.moves = 10; lv.seed = 7u;
    {
        GameController* c = controller_create(&lv, 1);
        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        S = controller_hud(c).score;
        TEST_ASSERT(S >= 6);
        controller_destroy(c);
    }

    /* target <= 0 一律 1 星 */
    for (i = 0; i < 2; i++) {
        GameController* c;
        lv.targetScore = targets[i];
        c = controller_create(&lv, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        TEST_ASSERT_EQ(1, controller_stars(c));
        controller_destroy(c);
    }

    /* 未达标：1 星 */
    lv.targetScore = S + 1;
    {
        GameController* c = controller_create(&lv, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        TEST_ASSERT_EQ(1, controller_stars(c));
        controller_destroy(c);
    }

    /* 达到 1.5 倍但未到 2 倍：2 星（边界含 S*2 == 3*target） */
    lv.targetScore = (2 * S) / 3;
    {
        GameController* c = controller_create(&lv, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        TEST_ASSERT_EQ(2, controller_stars(c));
        controller_destroy(c);
    }

    /* 达到 2 倍：3 星（边界含 S == 2*target） */
    lv.targetScore = S / 2;
    {
        GameController* c = controller_create(&lv, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        TEST_ASSERT_EQ(3, controller_stars(c));
        controller_destroy(c);
    }

    /* 显式星级边界（star2/star3）：配置后按边界判定，不再使用比例公式 */
    {
        LevelConfig cfg = { "阈值关卡", 1000000, 10, 7u, 0, 0, 0, 0 };
        GameController* c;

        cfg.star2 = S; cfg.star3 = 2 * S;
        c = controller_create(&cfg, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        TEST_ASSERT_EQ(S, controller_hud(c).score);
        TEST_ASSERT_EQ(2, controller_stars(c));
        controller_destroy(c);

        cfg.star2 = S; cfg.star3 = S;
        c = controller_create(&cfg, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        TEST_ASSERT_EQ(3, controller_stars(c));
        controller_destroy(c);

        cfg.star2 = S + 100; cfg.star3 = 2 * S + 100;
        c = controller_create(&cfg, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        TEST_ASSERT_EQ(1, controller_stars(c));
        controller_destroy(c);
    }
}

/* 双彩虹盘面：左上角 (0,0) 红彩虹、(0,1) 绿彩虹，其余为斜纹无匹配盘面 */
static const char* kDoubleRainbowBoard =
    "04 14 20 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n"
    "30 40 00 10 20 30 40 00\n"
    "40 00 10 20 30 40 00 10\n"
    "00 10 20 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n";

/* 联动盘面：第一行 (0,0) 红彩虹、(0,1) 红特殊宝石（参数 spToken）、(0,2) 红普通 */
static const char* kLinkRowsAfter0 =
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n"
    "30 40 00 10 20 30 40 00\n"
    "40 00 10 20 30 40 00 10\n"
    "00 10 20 30 40 00 10 20\n"
    "10 20 30 40 00 10 20 30\n"
    "20 30 40 00 10 20 30 40\n";

static int ext_make_link_board(char* buf, int cap, const char* spToken)
{
    return snprintf(buf, cap, "04 %s 00 30 40 00 10 20\n%s", spToken, kLinkRowsAfter0);
}

static int ext_is_cleared(const CascadeStep* step, int r, int c)
{
    int i;
    for (i = 0; i < step->clearedCount; i++) {
        if (step->cleared[i].r == r && step->cleared[i].c == c) return 1;
    }
    return 0;
}

static void test_extension_rainbow_pair_and_swap(void)
{
    BoardModel b;
    CascadeResult cas;
    Pos p00 = ctrl_pos(0, 0);
    Pos p01 = ctrl_pos(0, 1);
    Pos ha, hb;
    uint32_t rng0;
    BoardState snap0;
    int r, c;

    /* 1) match_is_rainbow_pair：越界/非彩虹返回 0，双彩虹返回 1，只读 */
    board_init(&b, 7u);
    TEST_ASSERT_EQ(1, board_load_dump(&b, kDoubleRainbowBoard));
    rng0 = b.rng;
    TEST_ASSERT_EQ(1, match_is_rainbow_pair(&b, p00, p01));
    TEST_ASSERT_EQ(0, match_is_rainbow_pair(&b, p00, ctrl_pos(0, 2)));
    TEST_ASSERT_EQ(0, match_is_rainbow_pair(&b, p00, ctrl_pos(-1, 0)));
    TEST_ASSERT_EQ(0, match_is_rainbow_pair(&b, p00, ctrl_pos(8, 0)));
    TEST_ASSERT_EQ(0, match_is_rainbow_pair(NULL, p00, p01));
    TEST_ASSERT_EQ(rng0, b.rng);
    /* 提示也能找到双彩虹这一组合法交换 */
    TEST_ASSERT_EQ(1, match_find_hint(&b, &ha, &hb));
    TEST_ASSERT_EQ(0, ha.r);
    TEST_ASSERT_EQ(0, ha.c);
    TEST_ASSERT_EQ(0, hb.r);
    TEST_ASSERT_EQ(1, hb.c);

    /* 2) 参数不合法时不改棋盘与 rng，结果清零 */
    snap0 = board_snapshot(&b);
    match_resolve_rainbow_swap(&b, p00, ctrl_pos(0, 2), &cas);
    TEST_ASSERT_EQ(0, cas.stepCount);
    TEST_ASSERT_EQ(0, cas.totalScore);
    {
        BoardState now = board_snapshot(&b);
        TEST_ASSERT(memcmp(&now, &snap0, sizeof(BoardState)) == 0);
    }
    TEST_ASSERT_EQ(rng0, b.rng);

    /* 3) 合法双彩虹：交换后第1轮清全屏64格 */
    match_resolve_rainbow_swap(&b, p00, p01, &cas);
    TEST_ASSERT(cas.stepCount >= 1);
    TEST_ASSERT_EQ(1, cas.steps[0].round);
    TEST_ASSERT_EQ(1, cas.steps[0].combo);
    TEST_ASSERT_EQ(64, cas.steps[0].clearedCount);
    TEST_ASSERT_EQ(0, cas.steps[0].spawnCount);
    TEST_ASSERT_EQ(640, cas.steps[0].score);
    TEST_ASSERT_EQ(0, cas.steps[0].cleared[0].r);
    TEST_ASSERT_EQ(0, cas.steps[0].cleared[0].c);
    TEST_ASSERT_EQ(7, cas.steps[0].cleared[63].r);
    TEST_ASSERT_EQ(7, cas.steps[0].cleared[63].c);
    /* before 是交换后的盘面：两格的彩虹互相换了位 */
    TEST_ASSERT_EQ(1, cas.steps[0].before.cells[0][0].color);   /* 原来是 (0,1) 的绿 */
    TEST_ASSERT_EQ(0, cas.steps[0].before.cells[0][1].color);   /* 原来是 (0,0) 的红 */
    {
        int sum = 0;
        for (r = 0; r < cas.stepCount; r++) sum += cas.steps[r].score;
        TEST_ASSERT_EQ(sum, cas.totalScore);
        for (c = 0; c < BOARD_COLS; c++) {
            TEST_ASSERT(board_at(&b, BOARD_ROWS - 1, c)->color != GEM_EMPTY);
        }
    }
}

static void test_extension_rainbow_swap_controller(void)
{
    LevelConfig lv = { "双彩虹", 1000000, 10, 123u };
    GameController* c = controller_create(&lv, 1);
    BoardState before;
    const TurnReport* rep;
    int i, sum = 0;

    TEST_ASSERT(c != NULL);
    if (c == NULL) return;
    ctrl_set_board(c, kDoubleRainbowBoard);
    before = board_snapshot(controller_board(c));

    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(0, 1)));
    rep = controller_last_report(c);
    TEST_ASSERT_EQ(TURN_DONE, rep->kind);
    TEST_ASSERT(rep->stepCount >= 1);
    TEST_ASSERT_EQ(64, rep->steps[0].clearedCount);
    TEST_ASSERT_EQ(640, rep->steps[0].score);
    for (i = 0; i < rep->stepCount; i++) sum += rep->steps[i].score;
    TEST_ASSERT_EQ(sum, rep->gained);
    TEST_ASSERT_EQ(rep->gained, controller_hud(c).score);
    TEST_ASSERT_EQ(9, controller_hud(c).movesLeft);
    TEST_ASSERT_EQ(PHASE_ANIMATING, controller_hud(c).phase);
    TEST_ASSERT(memcmp(&before, &rep->boardBefore, sizeof(BoardState)) == 0);

    /* 播完动画后撤销：棋盘、分数、步数完整恢复 */
    controller_finish_animation(c);
    controller_undo(c);
    TEST_ASSERT(ctrl_board_equals(c, before));
    TEST_ASSERT_EQ(0, controller_hud(c).score);
    TEST_ASSERT_EQ(10, controller_hud(c).movesLeft);
    TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
    controller_destroy(c);
}

static void test_extension_rainbow_linkage(void)
{
    const char* spTokens[] = { "01", "02", "03" };   /* LineH / LineV / Bomb */
    int t;

    for (t = 0; t < 3; t++) {
        char text[512];
        BoardModel b;
        CascadeResult cas;
        uint32_t rng0, rng1;
        uint8_t expectedColor;

        TEST_ASSERT(ext_make_link_board(text, (int)sizeof(text), spTokens[t]) > 0);
        board_init(&b, 99u);
        TEST_ASSERT_EQ(1, board_load_dump(&b, text));
        rng0 = b.rng;

        match_resolve_cascade(&b, &cas);
        TEST_ASSERT(cas.stepCount >= 1);
        if (cas.stepCount < 1) continue;

        /* 彩虹清以 (0,0) 为中心的 5×5（9格），其中 (0,1) 的行/列/炸弹被转为普通宝石保留 */
        TEST_ASSERT_EQ(1, cas.steps[0].round);
        TEST_ASSERT_EQ(1, cas.steps[0].combo);
        TEST_ASSERT_EQ(8, cas.steps[0].clearedCount);
        TEST_ASSERT_EQ(0, cas.steps[0].spawnCount);
        TEST_ASSERT_EQ(80, cas.steps[0].score);
        TEST_ASSERT_EQ(0, ext_is_cleared(&cas.steps[0], 0, 1));
        TEST_ASSERT_EQ(1, ext_is_cleared(&cas.steps[0], 0, 0));
        TEST_ASSERT_EQ(1, ext_is_cleared(&cas.steps[0], 2, 2));

        /* 转换后的普通宝石：颜色取自下一个 LCG 值，special 必为 NONE；重力后落到 (2,1) */
        rng1 = rng0 * 1664525u + 1013904223u;
        expectedColor = (uint8_t)((rng1 >> 16) % 5u);
        TEST_ASSERT_EQ(expectedColor, cas.steps[0].after.cells[2][1].color);
        TEST_ASSERT_EQ(SPECIAL_NONE, cas.steps[0].after.cells[2][1].special);
    }
}

/* ===== 拓展功能 04：自动洗牌（无合法交换时自动重排盘面） =====
   说明：实测 3,000,000 个种子用 board_init 生成的初始盘面全部有解（5 色 8×8 几乎不会
   自然无解），开局/重开时的自动洗牌无法用真实种子黑盒触发；这里用 board_load_dump
   摆出无解盘面（kNoMatchBoard，斜纹盘面没有任何可行交换），验证 finish_animation
   回到空闲前的洗牌行为——开局/重开路径与它共用同一个内部辅助函数。 */
static void test_extension_auto_shuffle(void)
{
    LevelConfig lv = { "洗牌", 1000000, 10, 7u };
    GameController* c;
    BoardState dead, before, shuffled;
    HudState h0, h1, h2;
    Pos a, b;

    /* 1) 有解盘面：回到空闲时不做洗牌，盘面逐格不变 */
    c = controller_create(&lv, 1);
    TEST_ASSERT(c != NULL);
    if (c == NULL) return;
    ctrl_set_board(c, kCornerBoard);
    before = board_snapshot(controller_board(c));
    TEST_ASSERT_EQ(1, controller_hint(c, &a, &b));
    controller_finish_animation(c);
    TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
    TEST_ASSERT(ctrl_board_equals(c, before));
    controller_destroy(c);

    /* 2) 无解盘面：回到空闲前自动洗牌，洗牌后盘面有解、无空格、分数步数不变 */
    c = controller_create(&lv, 1);
    TEST_ASSERT(c != NULL);
    if (c == NULL) return;
    ctrl_set_board(c, kNoMatchBoard);
    dead = board_snapshot(controller_board(c));
    h0 = controller_hud(c);
    TEST_ASSERT_EQ(0, controller_hint(c, &a, &b));   /* 摆出来的盘面确实无解 */
    controller_finish_animation(c);
    h1 = controller_hud(c);
    TEST_ASSERT_EQ(PHASE_IDLE, h1.phase);
    TEST_ASSERT_EQ(1, controller_hint(c, &a, &b));   /* 洗牌后必定能给出提示 */
    TEST_ASSERT(board_are_adjacent(a, b));
    TEST_ASSERT(!ctrl_board_equals(c, dead));        /* 盘面确实被重排过 */
    TEST_ASSERT_EQ(0, ctrl_count_empty(c));          /* 重排出来的盘面没有空格 */
    TEST_ASSERT_EQ(h0.score, h1.score);              /* 洗牌不改分数 */
    TEST_ASSERT_EQ(h0.movesLeft, h1.movesLeft);      /* 洗牌不扣步数 */
    TEST_ASSERT_EQ(1, controller_try_swap(c, a, b)); /* 洗牌后的提示交换确实合法 */
    controller_destroy(c);

    /* 3) 洗牌清空撤销栈：合法交换压栈后洗牌，再撤销应无效 */
    c = controller_create(&lv, 1);
    TEST_ASSERT(c != NULL);
    if (c == NULL) return;
    ctrl_set_board(c, kCornerBoard);
    TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
    h1 = controller_hud(c);                          /* 已加分、已扣 1 步 */
    TEST_ASSERT_EQ(PHASE_ANIMATING, h1.phase);
    ctrl_set_board(c, kNoMatchBoard);                /* 把动画后的盘面换成无解盘面 */
    TEST_ASSERT_EQ(0, controller_hint(c, &a, &b));
    controller_finish_animation(c);                  /* 未过关、步数未尽 → 洗牌 */
    h2 = controller_hud(c);
    TEST_ASSERT_EQ(PHASE_IDLE, h2.phase);
    TEST_ASSERT_EQ(1, controller_hint(c, &a, &b));
    TEST_ASSERT_EQ(h1.score, h2.score);
    TEST_ASSERT_EQ(h1.movesLeft, h2.movesLeft);
    shuffled = board_snapshot(controller_board(c));
    controller_undo(c);                              /* 撤销栈已清空：无效果 */
    h1 = controller_hud(c);
    TEST_ASSERT(ctrl_board_equals(c, shuffled));     /* 盘面保持洗牌结果 */
    TEST_ASSERT_EQ(h2.score, h1.score);
    TEST_ASSERT_EQ(h2.movesLeft, h1.movesLeft);
    TEST_ASSERT_EQ(PHASE_IDLE, h1.phase);
    controller_destroy(c);

    /* 4) 过关 / 失败判定顺序不变：过关、失败分支都不洗牌 */
    {
        LevelConfig win = { "过关", 10, 1, 7u };
        LevelConfig lose = { "失败", 1000000, 1, 7u };

        c = controller_create(&win, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        ctrl_set_board(c, kNoMatchBoard);
        controller_finish_animation(c);              /* 达标优先：不洗牌 */
        TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
        TEST_ASSERT_EQ(0, controller_hint(c, &a, &b));   /* 盘面仍是无解盘面 */
        controller_destroy(c);

        c = controller_create(&lose, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, ctrl_pos(0, 0), ctrl_pos(1, 0)));
        ctrl_set_board(c, kNoMatchBoard);
        controller_finish_animation(c);              /* 步数用尽：不洗牌 */
        TEST_ASSERT_EQ(PHASE_GAME_OVER, controller_hud(c).phase);
        TEST_ASSERT_EQ(0, controller_hint(c, &a, &b));   /* 盘面仍是无解盘面 */
        controller_destroy(c);
    }

    /* 5) 确定性：同 seed 同盘面两次洗牌结果一致，且与按公开规则镜像模拟一致 */
    c = controller_create(&lv, 1);
    TEST_ASSERT(c != NULL);
    if (c == NULL) return;
    ctrl_set_board(c, kNoMatchBoard);
    controller_finish_animation(c);
    {
        BoardState s1 = board_snapshot(controller_board(c));
        GameController* c2 = controller_create(&lv, 1);
        BoardModel mir;
        BoardState ms;
        Pos ma, mb;
        uint32_t seed;
        int t;

        ctrl_set_board(c2, kNoMatchBoard);
        controller_finish_animation(c2);
        {
            BoardState s2 = board_snapshot(controller_board(c2));
            TEST_ASSERT(memcmp(&s1, &s2, sizeof(BoardState)) == 0);
        }
        controller_destroy(c2);

        /* 镜像：board_init(seed) 之后的 rng 状态 → 反复「rng 推进一步当种子 + board_init」直到有解 */
        board_init(&mir, lv.seed);
        TEST_ASSERT_EQ(1, board_load_dump(&mir, kNoMatchBoard));
        for (t = 0; t < 100; t++) {
            seed = mir.rng * 1664525u + 1013904223u;
            board_init(&mir, seed);
            if (match_find_hint(&mir, &ma, &mb)) break;
        }
        TEST_ASSERT(t < 100);
        ms = board_snapshot(&mir);
        TEST_ASSERT(memcmp(&ms, &s1, sizeof(BoardState)) == 0);
    }
    controller_destroy(c);
}

/* ===== 拓展功能 05：特殊宝石组合（controller 侧） ===== */
static void test_extension_special_combo(void)
{
    LevelConfig lv = { "组合", 1000000, 10, 7u };
    GameController* c;
    BoardModel* b;
    BoardState before;
    HudState h0, h1, h2;
    const TurnReport* rep;
    Pos a = { 3, 3 };
    Pos b2 = { 3, 4 };
    Pos ha = { -1, -1 };
    Pos hb = { -1, -1 };
    Gem g;

    c = controller_create(&lv, 1);
    TEST_ASSERT(c != NULL);
    if (c == NULL) return;
    ctrl_set_board(c, kNoMatchBoard);
    b = (BoardModel*)controller_board(c);
    /* 斜纹盘面没有普通三连；把 (3,3)、(3,4) 放成行宝石 + 炸弹，颜色保持原样 */
    g = *board_at(b, 3, 3); g.special = SPECIAL_LINE_H; board_set(b, a, g);
    g = *board_at(b, 3, 4); g.special = SPECIAL_BOMB; board_set(b, b2, g);

    h0 = controller_hud(c);
    before = board_snapshot(controller_board(c));
    TEST_ASSERT_EQ(1, controller_hint(c, &ha, &hb));
    TEST_ASSERT_EQ(3, ha.r);
    TEST_ASSERT_EQ(3, ha.c);
    TEST_ASSERT_EQ(3, hb.r);
    TEST_ASSERT_EQ(4, hb.c);

    /* 组合交换合法：不构成普通三连也执行 */
    TEST_ASSERT_EQ(1, controller_try_swap(c, a, b2));
    h1 = controller_hud(c);
    TEST_ASSERT_EQ(PHASE_ANIMATING, h1.phase);
    TEST_ASSERT(h1.score > h0.score);
    TEST_ASSERT_EQ(h0.movesLeft - 1, h1.movesLeft);
    rep = controller_last_report(c);
    TEST_ASSERT(rep != NULL);
    TEST_ASSERT_EQ(TURN_DONE, rep->kind);
    TEST_ASSERT_EQ(3, rep->a.r);
    TEST_ASSERT_EQ(3, rep->a.c);
    TEST_ASSERT_EQ(3, rep->b.r);
    TEST_ASSERT_EQ(4, rep->b.c);
    TEST_ASSERT_EQ(h1.score - h0.score, rep->gained);
    TEST_ASSERT(rep->stepCount >= 1);
    TEST_ASSERT_EQ(1, rep->steps[0].round);
    TEST_ASSERT_EQ(0, rep->steps[0].spawnCount);
    /* 线+炸弹：交换后炸弹在 (3,3)，第 1 轮清 3 行 + 3 列共 39 格、390 分 */
    TEST_ASSERT_EQ(39, rep->steps[0].clearedCount);
    TEST_ASSERT_EQ(390, rep->steps[0].score);
    TEST_ASSERT(memcmp(&rep->boardBefore, &before, sizeof(BoardState)) == 0);
    {
        BoardState cur = board_snapshot(controller_board(c));
        TEST_ASSERT(memcmp(&cur, &rep->steps[rep->stepCount - 1].after, sizeof(BoardState)) == 0);
    }

    /* 动画中再尝试交换无效，状态不变 */
    TEST_ASSERT_EQ(0, controller_try_swap(c, ha, hb));
    {
        HudState hMid = controller_hud(c);
        TEST_ASSERT_EQ(h1.score, hMid.score);
        TEST_ASSERT_EQ(h1.movesLeft, hMid.movesLeft);
        TEST_ASSERT_EQ(PHASE_ANIMATING, hMid.phase);
    }

    /* 播完动画回到空闲后撤销：棋盘、分数、步数恢复到交换前 */
    controller_finish_animation(c);
    TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
    controller_undo(c);
    h2 = controller_hud(c);
    TEST_ASSERT_EQ(PHASE_IDLE, h2.phase);
    TEST_ASSERT_EQ(h0.score, h2.score);
    TEST_ASSERT_EQ(h0.movesLeft, h2.movesLeft);
    {
        BoardState afterUndo = board_snapshot(controller_board(c));
        TEST_ASSERT(memcmp(&before, &afterUndo, sizeof(BoardState)) == 0);
    }

    /* 彩虹 + 行宝石且不构成三连：不是组合，按非法交换处理 */
    {
        Pos p0 = { 0, 0 };
        Pos p1 = { 0, 1 };
        ctrl_set_board(c, kNoMatchBoard);
        b = (BoardModel*)controller_board(c);
        g = *board_at(b, 0, 0); g.special = SPECIAL_RAINBOW; board_set(b, p0, g);
        g = *board_at(b, 0, 1); g.special = SPECIAL_LINE_H; board_set(b, p1, g);
        h0 = controller_hud(c);
        before = board_snapshot(controller_board(c));
        TEST_ASSERT_EQ(0, controller_try_swap(c, p0, p1));
        rep = controller_last_report(c);
        TEST_ASSERT_EQ(TURN_INVALID_SWAP, rep->kind);
        h1 = controller_hud(c);
        TEST_ASSERT_EQ(h0.score, h1.score);
        TEST_ASSERT_EQ(h0.movesLeft, h1.movesLeft);
        TEST_ASSERT_EQ(PHASE_IDLE, h1.phase);
        {
            BoardState cur = board_snapshot(controller_board(c));
            TEST_ASSERT(memcmp(&before, &cur, sizeof(BoardState)) == 0);
        }
    }
    controller_destroy(c);
}

/* ===== 拓展功能 06：收集目标关卡 ===== */

/* 按公开规则从 TurnReport 统计一次回合清除的指定颜色颗数 */
static int ctrl_count_report_color(const TurnReport* rep, int color)
{
    int total = 0;
    for (int i = 0; i < rep->stepCount; i++) {
        const CascadeStep* s = &rep->steps[i];
        for (int k = 0; k < s->clearedCount; k++) {
            Pos p = s->cleared[k];
            if ((int)s->before.cells[p.r][p.c].color == color) {
                total++;
            }
        }
    }
    return total;
}

static void test_extension_collection_goal(void)
{
    /* 1) 字段填充、计数、撤销、重开、自动洗牌保留计数 */
    {
        LevelConfig lv = { "收集", 1000000, 10, 7u, GEM_RED, 1000 };
        GameController* c = controller_create(&lv, 1);
        BoardState before;
        HudState h0, h1, h2, h3;
        Pos a = { 0, 0 };
        Pos b = { 1, 0 };
        int count;

        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        h0 = controller_hud(c);
        TEST_ASSERT_EQ(1000, h0.goalCount);
        TEST_ASSERT_EQ(GEM_RED, h0.goalColor);
        TEST_ASSERT_EQ(0, h0.goalCollected);

        ctrl_set_board(c, kCornerBoard);
        before = board_snapshot(controller_board(c));
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        count = ctrl_count_report_color(controller_last_report(c), GEM_RED);
        TEST_ASSERT(count > 0);
        h1 = controller_hud(c);
        TEST_ASSERT_EQ(count, h1.goalCollected);
        TEST_ASSERT_EQ(PHASE_ANIMATING, h1.phase);

        controller_finish_animation(c);
        h2 = controller_hud(c);
        TEST_ASSERT_EQ(PHASE_IDLE, h2.phase);
        TEST_ASSERT_EQ(count, h2.goalCollected);

        controller_undo(c);
        h3 = controller_hud(c);
        TEST_ASSERT_EQ(0, h3.goalCollected);
        TEST_ASSERT_EQ(h0.score, h3.score);
        TEST_ASSERT_EQ(h0.movesLeft, h3.movesLeft);
        {
            BoardState cur = board_snapshot(controller_board(c));
            TEST_ASSERT(memcmp(&before, &cur, sizeof(BoardState)) == 0);
        }

        /* 自动洗牌不清零收集计数 */
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        controller_finish_animation(c);
        count = controller_hud(c).goalCollected;
        TEST_ASSERT(count > 0);
        ctrl_set_board(c, kNoMatchBoard);
        controller_finish_animation(c);
        TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
        TEST_ASSERT_EQ(count, controller_hud(c).goalCollected);

        /* 重开清零 */
        controller_restart_level(c);
        TEST_ASSERT_EQ(0, controller_hud(c).goalCollected);
        controller_destroy(c);
    }

    /* 2) 收集达标即过关（即使分数远低于 targetScore）；计数不封顶；恰好等于 goalCount 过关 */
    {
        LevelConfig lv = { "过关", 1000000, 1, 7u, GEM_RED, 1 };
        GameController* c = controller_create(&lv, 1);
        Pos a = { 0, 0 };
        Pos b = { 1, 0 };
        int count;

        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        controller_finish_animation(c);
        TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
        TEST_ASSERT(controller_hud(c).score < 1000000);
        TEST_ASSERT(controller_hud(c).goalCollected >= 1);
        /* 收集关等级按消除目标色颗数与 goalCount 的比值：3 颗 / 目标 1 颗 >= 2 倍 → 3 星 */
        TEST_ASSERT_EQ(3, controller_stars(c));
        controller_destroy(c);

        /* 先用大目标探出同一盘面/seed 下的实际收集数，再用该数作为目标 */
        {
            LevelConfig probe = { "探", 1000000, 10, 7u, GEM_RED, 1000 };
            GameController* pc = controller_create(&probe, 1);
            ctrl_set_board(pc, kCornerBoard);
            TEST_ASSERT_EQ(1, controller_try_swap(pc, a, b));
            count = controller_hud(pc).goalCollected;
            controller_destroy(pc);
        }
        TEST_ASSERT(count >= 3);

        {
            LevelConfig eq = { "恰好", 1000000, 1, 7u, GEM_RED, count };
            c = controller_create(&eq, 1);
            ctrl_set_board(c, kCornerBoard);
            TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
            TEST_ASSERT_EQ(count, controller_hud(c).goalCollected);
            controller_finish_animation(c);
            TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
            TEST_ASSERT_EQ(1, controller_stars(c));   /* 恰好 1 倍目标：1 星 */
            controller_destroy(c);
        }
        {
            LevelConfig over = { "超过", 1000000, 1, 7u, GEM_RED, count - 1 };
            c = controller_create(&over, 1);
            ctrl_set_board(c, kCornerBoard);
            TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
            TEST_ASSERT_EQ(count, controller_hud(c).goalCollected);
            TEST_ASSERT(controller_hud(c).goalCollected > controller_hud(c).goalCount);
            controller_finish_animation(c);
            TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
            TEST_ASSERT_EQ(2, controller_stars(c));   /* count/count-1 = 1.5 倍：2 星 */
            controller_destroy(c);
        }
    }

    /* 3) 收集未达标且步数用完：即使分数超过 targetScore 也判失败 */
    {
        LevelConfig lv = { "失败", 1, 1, 7u, GEM_RED, 1000 };
        GameController* c = controller_create(&lv, 1);
        Pos a = { 0, 0 };
        Pos b = { 1, 0 };

        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        TEST_ASSERT(controller_hud(c).score >= 1);
        TEST_ASSERT(controller_hud(c).goalCollected > 0);
        controller_finish_animation(c);
        TEST_ASSERT_EQ(PHASE_GAME_OVER, controller_hud(c).phase);
        TEST_ASSERT_EQ(1, controller_stars(c));   /* 未达标：1 星 */
        controller_destroy(c);
    }

    /* 4) 分数目标关兼容：旧式 4 字段初始化补 0，HUD 三个字段为 0，行为不变 */
    {
        LevelConfig lv = { "分数", 1000, 10, 7u };
        GameController* c = controller_create(&lv, 1);
        Pos a = { 0, 0 };
        Pos b = { 1, 0 };
        HudState h;

        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        h = controller_hud(c);
        TEST_ASSERT_EQ(0, h.goalCount);
        TEST_ASSERT_EQ(0, h.goalColor);
        TEST_ASSERT_EQ(0, h.goalCollected);
        TEST_ASSERT(h.score < 1000);
        controller_finish_animation(c);
        TEST_ASSERT_EQ(PHASE_IDLE, controller_hud(c).phase);
        controller_destroy(c);
    }

    /* 5) 切关 / 重新开始清零并按新关卡配置：next_level 后取第二关的 goalColor / goalCount */
    {
        LevelConfig levels[2] = {
            { "第1关", 1000000, 1, 7u, GEM_RED, 1 },
            { "第2关", 1000000, 10, 9u, GEM_BLUE, 50 }
        };
        GameController* c = controller_create(levels, 2);
        Pos a = { 0, 0 };
        Pos b = { 1, 0 };
        HudState h;

        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        controller_finish_animation(c);
        TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
        TEST_ASSERT(controller_hud(c).goalCollected > 0);

        controller_next_level(c);
        h = controller_hud(c);
        TEST_ASSERT_EQ(1, h.level);
        TEST_ASSERT_EQ(0, h.goalCollected);
        TEST_ASSERT_EQ(GEM_BLUE, h.goalColor);
        TEST_ASSERT_EQ(50, h.goalCount);
        TEST_ASSERT_EQ(PHASE_IDLE, h.phase);

        controller_start_level(c, 0);
        h = controller_hud(c);
        TEST_ASSERT_EQ(0, h.goalCollected);
        TEST_ASSERT_EQ(GEM_RED, h.goalColor);
        TEST_ASSERT_EQ(1, h.goalCount);
        controller_destroy(c);
    }

    /* 6) goalColor 越界按红色处理 */
    {
        LevelConfig lv = { "越界色", 1000000, 1, 7u, 99, 1 };
        GameController* c = controller_create(&lv, 1);
        Pos a = { 0, 0 };
        Pos b = { 1, 0 };

        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        TEST_ASSERT_EQ(GEM_RED, controller_hud(c).goalColor);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        controller_finish_animation(c);
        TEST_ASSERT_EQ(PHASE_LEVEL_CLEAR, controller_hud(c).phase);
        controller_destroy(c);
    }

    /* 7) 组合交换与双彩虹交换同样按 steps 计数 */
    {
        LevelConfig combo = { "组合计数", 1000000, 10, 7u, GEM_GREEN, 1000 };
        GameController* c = controller_create(&combo, 1);
        BoardModel* b = (BoardModel*)controller_board(c);
        Pos p33 = { 3, 3 };
        Pos p34 = { 3, 4 };
        Gem g;
        int color, expected;

        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        ctrl_set_board(c, kNoMatchBoard);
        g = *board_at(b, 3, 3); color = g.color; g.special = SPECIAL_LINE_H; board_set(b, p33, g);
        g = *board_at(b, 3, 4); g.special = SPECIAL_BOMB; board_set(b, p34, g);
        {
            LevelConfig lv2 = { "组合计数", 1000000, 10, 7u, color, 1000 };
            controller_destroy(c);
            c = controller_create(&lv2, 1);
            ctrl_set_board(c, kNoMatchBoard);
            b = (BoardModel*)controller_board(c);
            g = *board_at(b, 3, 3); g.special = SPECIAL_LINE_H; board_set(b, p33, g);
            g = *board_at(b, 3, 4); g.special = SPECIAL_BOMB; board_set(b, p34, g);
        }
        TEST_ASSERT_EQ(1, controller_try_swap(c, p33, p34));
        expected = ctrl_count_report_color(controller_last_report(c), color);
        TEST_ASSERT(expected > 0);
        TEST_ASSERT_EQ(expected, controller_hud(c).goalCollected);
        controller_destroy(c);

        {
            LevelConfig rr = { "双彩虹计数", 1000000, 10, 7u, GEM_RED, 1000 };
            Pos p00 = { 0, 0 };
            Pos p01 = { 0, 1 };
            int round1 = 0;
            const TurnReport* rep;

            c = controller_create(&rr, 1);
            TEST_ASSERT(c != NULL);
            ctrl_set_board(c, kNoMatchBoard);
            b = (BoardModel*)controller_board(c);
            g = *board_at(b, 0, 0); g.special = SPECIAL_RAINBOW; board_set(b, p00, g);
            g = *board_at(b, 0, 1); g.special = SPECIAL_RAINBOW; board_set(b, p01, g);
            TEST_ASSERT_EQ(1, controller_try_swap(c, p00, p01));
            rep = controller_last_report(c);
            TEST_ASSERT(rep->stepCount >= 1);
            for (int k = 0; k < rep->steps[0].clearedCount; k++) {
                Pos p = rep->steps[0].cleared[k];
                if ((int)rep->steps[0].before.cells[p.r][p.c].color == GEM_RED) {
                    round1++;
                }
            }
            TEST_ASSERT(round1 > 0);
            expected = ctrl_count_report_color(rep, GEM_RED);
            TEST_ASSERT(expected >= round1);
            TEST_ASSERT_EQ(expected, controller_hud(c).goalCollected);
            controller_destroy(c);
        }
    }

    /* 8) 显式星级边界：收集关按最终收集颗数与 star2/star3 边界判定 */
    {
        LevelConfig lv = { "收集阈值", 1000000, 1, 7u, GEM_RED, 1000, 3, 4 };
        Pos a = { 0, 0 };
        Pos b = { 1, 0 };
        GameController* c = controller_create(&lv, 1);
        TEST_ASSERT(c != NULL);
        if (c == NULL) return;
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        TEST_ASSERT_EQ(3, controller_hud(c).goalCollected);
        TEST_ASSERT_EQ(2, controller_stars(c));   /* 3 >= star2(3) 且 < star3(4) */
        controller_destroy(c);

        lv.star2 = 3; lv.star3 = 3;
        c = controller_create(&lv, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        TEST_ASSERT_EQ(3, controller_stars(c));   /* 3 >= star3(3) */
        controller_destroy(c);

        lv.star2 = 4; lv.star3 = 5;
        c = controller_create(&lv, 1);
        ctrl_set_board(c, kCornerBoard);
        TEST_ASSERT_EQ(1, controller_try_swap(c, a, b));
        TEST_ASSERT_EQ(1, controller_stars(c));   /* 3 < star2(4) */
        controller_destroy(c);
    }
}

void run_controller_tests(void)
{
    test_invalid_swap();
    test_cross_match_counted_once();
    test_cascade_no_empty_and_total();
    test_boundary_swaps();
    test_undo_restores();
    test_level_clear_and_game_over();
    test_next_level();
    test_hint();
    test_config_accessors_and_restart();
    test_select_cell_rules();
    test_stress_random_walk();
    test_extension_stars();
    test_extension_rainbow_pair_and_swap();
    test_extension_rainbow_swap_controller();
    test_extension_rainbow_linkage();
    test_extension_auto_shuffle();
    test_extension_special_combo();
    test_extension_collection_goal();
}

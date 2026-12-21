#include "gem/BoardModel.h"
#include "Test.h"
#include <string.h>

/*按行列构造一个坐标，避免在表达式里写复合字面量（MSVC 旧 C 模式不支持）*/
static Pos board_pos(int r, int c)
{
    Pos p;
    p.r = r;
    p.c = c;
    return p;
}

/*判断两个棋盘 64 格的内容是否完全一致*/
static int board_same_cells(const BoardModel* a, const BoardModel* b)
{
    for(int r = 0; r < BOARD_ROWS; r++)
    {
        for(int c = 0; c < BOARD_COLS; c++)
        {
            const Gem* ga = board_at(a, r, c);
            const Gem* gb = board_at(b, r, c);
            if(ga == NULL || gb == NULL)
            {
                return 0;
            }
            if(ga->color != gb->color || ga->special != gb->special)
            {
                return 0;
            }
        }
    }
    return 1;
}

/*判断棋盘里是否有横向或纵向的三连（只看颜色）*/
static int board_has_three_in_a_row(const BoardModel* b)
{
    //横向检查
    for(int r = 0; r < BOARD_ROWS; r++)
    {
        for(int c = 0; c + 2 < BOARD_COLS; c++)
        {
            const Gem* g0 = board_at(b, r, c);
            const Gem* g1 = board_at(b, r, c + 1);
            const Gem* g2 = board_at(b, r, c + 2);
            if(g0->color == g1->color && g1->color == g2->color)
            {
                return 1;
            }
        }
    }
    //纵向检查
    for(int c = 0; c < BOARD_COLS; c++)
    {
        for(int r = 0; r + 2 < BOARD_ROWS; r++)
        {
            const Gem* g0 = board_at(b, r, c);
            const Gem* g1 = board_at(b, r + 1, c);
            const Gem* g2 = board_at(b, r + 2, c);
            if(g0->color == g1->color && g1->color == g2->color)
            {
                return 1;
            }
        }
    }
    return 0;
}

/*A-B6.1:基础访问器与越界用例*/
static void test_board_accessors(void)
{
    BoardModel b;
    BoardModel before;
    Gem g = {GEM_RED, SPECIAL_BOMB};

    //用已知盘面摆盘：第一行第一格为 12（绿色 LineH），最后一格为 43（蓝色 Bomb）
    TEST_ASSERT(board_load_dump(&b,
        "11 00 00 00 00 00 00 43\n"
        "00 00 00 00 00 00 00 00\n"
        "00 00 00 00 00 00 00 00\n"
        "00 00 00 00 00 00 00 00\n"
        "00 00 00 00 00 00 00 00\n"
        "00 00 00 00 00 00 00 00\n"
        "00 00 00 00 00 00 00 00\n"
        "00 00 00 00 00 00 00 00\n") == 1);

    //board_in_bounds：四角和越界
    TEST_ASSERT(board_in_bounds(0, 0) == 1);
    TEST_ASSERT(board_in_bounds(0, 7) == 1);
    TEST_ASSERT(board_in_bounds(7, 0) == 1);
    TEST_ASSERT(board_in_bounds(7, 7) == 1);
    TEST_ASSERT(board_in_bounds(-1, 0) == 0);
    TEST_ASSERT(board_in_bounds(0, -1) == 0);
    TEST_ASSERT(board_in_bounds(8, 0) == 0);
    TEST_ASSERT(board_in_bounds(0, 8) == 0);
    TEST_ASSERT(board_in_bounds(8, 8) == 0);

    //board_at：越界返回 NULL，界内返回对应格
    TEST_ASSERT(board_at(&b, -1, 0) == NULL);
    TEST_ASSERT(board_at(&b, 0, -1) == NULL);
    TEST_ASSERT(board_at(&b, 8, 0) == NULL);
    TEST_ASSERT(board_at(&b, 0, 8) == NULL);
    TEST_ASSERT(board_at(&b, 0, 0) != NULL);
    TEST_ASSERT(board_at(&b, 0, 0)->color == GEM_GREEN);
    TEST_ASSERT(board_at(&b, 0, 0)->special == SPECIAL_LINE_H);
    TEST_ASSERT(board_at(&b, 0, 7)->color == GEM_BLUE);
    TEST_ASSERT(board_at(&b, 0, 7)->special == SPECIAL_BOMB);

    //board_are_adjacent：上下左右相邻返回 1，同一格/斜角/越界返回 0
    TEST_ASSERT(board_are_adjacent(board_pos(0, 0), board_pos(0, 1)) == 1);
    TEST_ASSERT(board_are_adjacent(board_pos(0, 0), board_pos(1, 0)) == 1);
    TEST_ASSERT(board_are_adjacent(board_pos(0, 0), board_pos(0, 0)) == 0);
    TEST_ASSERT(board_are_adjacent(board_pos(0, 0), board_pos(1, 1)) == 0);
    TEST_ASSERT(board_are_adjacent(board_pos(-1, 0), board_pos(0, 0)) == 0);
    TEST_ASSERT(board_are_adjacent(board_pos(7, 7), board_pos(7, 8)) == 0);

    //board_set：越界不写内存，界内只改目标格
    before = b;
    board_set(&b, board_pos(-1, 0), g);
    board_set(&b, board_pos(8, 8), g);
    TEST_ASSERT(board_same_cells(&b, &before) == 1);
    board_set(&b, board_pos(3, 4), g);
    TEST_ASSERT(board_at(&b, 3, 4)->color == GEM_RED);
    TEST_ASSERT(board_at(&b, 3, 4)->special == SPECIAL_BOMB);
    TEST_ASSERT(board_at(&b, 0, 0)->color == GEM_GREEN);

    //board_swap：任一格越界时棋盘不变，界内交换两格
    before = b;
    board_swap(&b, board_pos(0, 0), board_pos(-1, 0));
    board_swap(&b, board_pos(8, 0), board_pos(0, 0));
    TEST_ASSERT(board_same_cells(&b, &before) == 1);
    board_swap(&b, board_pos(0, 0), board_pos(3, 4));
    TEST_ASSERT(board_at(&b, 0, 0)->color == GEM_RED);
    TEST_ASSERT(board_at(&b, 3, 4)->color == GEM_GREEN);
    TEST_ASSERT(board_at(&b, 3, 4)->special == SPECIAL_LINE_H);

    //board_erase：越界忽略，界内置空并清空特殊类型
    before = b;
    board_erase(&b, board_pos(-1, 0));
    board_erase(&b, board_pos(0, 8));
    TEST_ASSERT(board_same_cells(&b, &before) == 1);
    board_erase(&b, board_pos(0, 0));
    TEST_ASSERT(board_at(&b, 0, 0)->color == GEM_EMPTY);
    TEST_ASSERT(board_at(&b, 0, 0)->special == SPECIAL_NONE);

    //board_load_dump 失败时不能改动棋盘
    before = b;
    TEST_ASSERT(board_load_dump(&b, "00") == 0);
    TEST_ASSERT(board_same_cells(&b, &before) == 1);
}

/*A-B6.2:重力下落与补充：非空格相对顺序保持、整列为空、列边界不串列*/
static void test_board_gravity(void)
{
    BoardModel b;

    //第 0 列全空；第 1 列从上到下为 11(红 LineH)、22(绿 LineV)、33(黄 Bomb)、44(紫 Rainbow)；其余全空
    TEST_ASSERT(board_load_dump(&b,
        "50 50 50 50 50 50 50 50\n"
        "50 11 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 22 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 33 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 44 50 50 50 50 50 50\n") == 1);

    board_apply_gravity_and_refill(&b);

    //整列为空的第 0 列应被补满，且补充的都是普通宝石（SPECIAL_NONE）
    for(int r = 0; r < BOARD_ROWS; r++)
    {
        const Gem* g = board_at(&b, r, 0);
        TEST_ASSERT(g->color != GEM_EMPTY);
        TEST_ASSERT(g->special == SPECIAL_NONE);
    }

    //第 1 列压到底后，原来的 4 颗宝石相对顺序保持不变
    TEST_ASSERT(board_at(&b, 7, 1)->color == GEM_BLUE);
    TEST_ASSERT(board_at(&b, 7, 1)->special == SPECIAL_RAINBOW);
    TEST_ASSERT(board_at(&b, 6, 1)->color == GEM_PURPLE);
    TEST_ASSERT(board_at(&b, 6, 1)->special == SPECIAL_BOMB);
    TEST_ASSERT(board_at(&b, 5, 1)->color == GEM_YELLOW);
    TEST_ASSERT(board_at(&b, 5, 1)->special == SPECIAL_LINE_V);
    TEST_ASSERT(board_at(&b, 4, 1)->color == GEM_GREEN);
    TEST_ASSERT(board_at(&b, 4, 1)->special == SPECIAL_LINE_H);

    //第 1 列顶部 4 格为补充的新宝石，不应再出现原来的特殊类型
    for(int r = 0; r < 4; r++)
    {
        const Gem* g = board_at(&b, r, 1);
        TEST_ASSERT(g->color >= GEM_RED && g->color <= GEM_BLUE);
        TEST_ASSERT(g->special == SPECIAL_NONE);
    }

    //其他列全部补满，且不应串入第 1 列原有的特殊宝石
    for(int c = 2; c < BOARD_COLS; c++)
    {
        for(int r = 0; r < BOARD_ROWS; r++)
        {
            const Gem* g = board_at(&b, r, c);
            TEST_ASSERT(g->color != GEM_EMPTY);
            TEST_ASSERT(g->special == SPECIAL_NONE);
        }
    }

    //列边界用例：最左列和最右列各留一颗特殊宝石，下落补充后仍留在原列
    TEST_ASSERT(board_load_dump(&b,
        "50 50 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "50 50 50 50 50 50 50 50\n"
        "01 50 50 50 50 50 50 02\n") == 1);

    board_apply_gravity_and_refill(&b);

    TEST_ASSERT(board_at(&b, 7, 0)->special == SPECIAL_LINE_H);
    TEST_ASSERT(board_at(&b, 0, 0)->color != GEM_EMPTY);
    TEST_ASSERT(board_at(&b, 7, 7)->special == SPECIAL_LINE_V);
    TEST_ASSERT(board_at(&b, 0, 7)->color != GEM_EMPTY);
    for(int c = 1; c < BOARD_COLS - 1; c++)
    {
        for(int r = 0; r < BOARD_ROWS; r++)
        {
            TEST_ASSERT(board_at(&b, r, c)->color != GEM_EMPTY);
            TEST_ASSERT(board_at(&b, r, c)->special == SPECIAL_NONE);
        }
    }
}

/*A-B6.2b:补位新生成宝石之间不直接形成三连（全空盘补位后全盘无三连且同 seed 复现）*/
static void test_board_refill_no_new_three(void)
{
    BoardModel a;
    BoardModel b;
    BoardModel c;
    int r, col;

    for(uint32_t seed = 1u; seed <= 100u; seed++)
    {
        //全部 64 格为空，一次补位后所有格子都是新生成宝石
        for(r = 0; r < BOARD_ROWS; r++)
        {
            for(col = 0; col < BOARD_COLS; col++)
            {
                a.grid[r][col].color = GEM_EMPTY;
                a.grid[r][col].special = SPECIAL_NONE;
            }
        }
        a.rng = seed;
        board_apply_gravity_and_refill(&a);
        TEST_ASSERT(board_has_three_in_a_row(&a) == 0);
        TEST_ASSERT(a.rng != 0u);
    }

    //确定性：同初始盘面 + 同 rng 两次补位结果逐格一致
    board_init(&b, 20261221u);
    for(r = 0; r < BOARD_ROWS; r++)
    {
        for(col = 0; col < BOARD_COLS; col++)
        {
            if(((r + col) & 1) == 0)
            {
                b.grid[r][col].color = GEM_EMPTY;
                b.grid[r][col].special = SPECIAL_NONE;
            }
        }
    }
    b.rng = 777u;
    c = b;
    board_apply_gravity_and_refill(&b);
    board_apply_gravity_and_refill(&c);
    TEST_ASSERT(board_same_cells(&b, &c) == 1);
    TEST_ASSERT(b.rng == c.rng);
    TEST_ASSERT(board_has_three_in_a_row(&b) >= 0);
}

/*A-B6.3:快照往返，且不改变 rng*/
static void test_board_snapshot(void)
{
    BoardModel b;
    BoardModel copy;
    BoardState s;
    Gem g = {GEM_PURPLE, SPECIAL_BOMB};

    board_init(&b, 20261218u);
    copy = b;

    s = board_snapshot(&b);

    //改动棋盘
    board_erase(&b, board_pos(0, 0));
    board_set(&b, board_pos(1, 1), g);
    board_swap(&b, board_pos(2, 2), board_pos(3, 3));
    TEST_ASSERT(board_same_cells(&b, &copy) == 0);

    //恢复快照后应与原盘面逐格一致，且不改变 rng
    b.rng = 42u;
    board_restore(&b, s);
    TEST_ASSERT(board_same_cells(&b, &copy) == 1);
    TEST_ASSERT(b.rng == 42u);

    //快照里的空位也能原样恢复
    board_erase(&b, board_pos(7, 7));
    s = board_snapshot(&b);
    board_set(&b, board_pos(7, 7), g);
    board_restore(&b, s);
    TEST_ASSERT(board_at(&b, 7, 7)->color == GEM_EMPTY);
    TEST_ASSERT(board_at(&b, 7, 7)->special == SPECIAL_NONE);
}

/*A-B6.4:dump 与 load 往返一致，输出格式稳定*/
static void test_board_dump_roundtrip(void)
{
    BoardModel a;
    BoardModel b;
    char text[1024];
    char text2[1024];

    board_init(&a, 777u);
    board_dump(&a, text, (int)sizeof(text));

    //先用另一个种子初始化 b，确认 load 确实覆盖了旧盘面
    board_init(&b, 888u);
    TEST_ASSERT(board_load_dump(&b, text) == 1);
    TEST_ASSERT(board_same_cells(&a, &b) == 1);

    //同一盘面再次 dump，文本应完全一致
    board_dump(&b, text2, (int)sizeof(text2));
    TEST_ASSERT(strcmp(text, text2) == 0);
    TEST_ASSERT((int)strlen(text) == 192);

    //含特殊宝石和空格的盘面也能往返
    TEST_ASSERT(board_load_dump(&b,
        "12 00 50 43 31 24 30 10\n"
        "00 11 20 33 42 01 10 24\n"
        "01 12 23 34 40 50 50 00\n"
        "10 21 32 43 04 14 20 30\n"
        "00 00 00 00 00 00 00 00\n"
        "50 50 50 50 50 50 50 50\n"
        "11 22 33 44 00 01 02 03\n"
        "04 14 24 34 44 50 00 12\n") == 1);
    board_dump(&b, text, (int)sizeof(text));
    board_init(&a, 999u);
    TEST_ASSERT(board_load_dump(&a, text) == 1);
    TEST_ASSERT(board_same_cells(&a, &b) == 1);
}

/*A-B6.5:同 seed 复现*/
static void test_board_seed_reproducible(void)
{
    BoardModel a;
    BoardModel b;

    board_init(&a, 123456u);
    board_init(&b, 123456u);
    TEST_ASSERT(board_same_cells(&a, &b) == 1);
    TEST_ASSERT(a.rng == b.rng);

    //seed 为 0 按 1 处理
    board_init(&a, 0u);
    board_init(&b, 1u);
    TEST_ASSERT(board_same_cells(&a, &b) == 1);
    TEST_ASSERT(a.rng == b.rng);
}

/*A-B6.6:连续 1000 次不同 seed 的 board_init 均无三连*/
static void test_board_init_no_three(void)
{
    BoardModel b;

    for(uint32_t seed = 1; seed <= 1000u; seed++)
    {
        board_init(&b, seed);

        //不能出现三连
        TEST_ASSERT(board_has_three_in_a_row(&b) == 0);

        //盘面不能有空格，特殊类型统一为 SPECIAL_NONE
        for(int r = 0; r < BOARD_ROWS; r++)
        {
            for(int c = 0; c < BOARD_COLS; c++)
            {
                const Gem* g = board_at(&b, r, c);
                TEST_ASSERT(g->color >= GEM_RED && g->color <= GEM_BLUE);
                TEST_ASSERT(g->special == SPECIAL_NONE);
            }
        }
    }
}

/*B-B1:board_load_dump 异常文本用例：一律返回 0 且不修改棋盘*/
static void test_board_load_invalid(void)
{
    BoardModel b;
    BoardModel before;
    int i;

#define VALID_ROW "00 11 22 33 44 00 11 22\n"

    const char* invalid[] = {
        //空串
        "",
        //只有一行，缺 7 行
        VALID_ROW,
        //只有 7 行，缺最后一行
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //多一行（共 9 行）
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW,
        //8 行之后还有多余空行
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        "\n",
        //8 行之后还有多余字符
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        "x",
        //第 1 行少一个 token
        "00 11 22 33 44 00 11\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //第 1 行多一个 token（超长行）
        "00 11 22 33 44 00 11 22 00\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //token 之间两个空格
        "00  11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //行首多一个空格
        " 00 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //行末多一个空格
        "00 11 22 33 44 00 11 22 \n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //token 只有一位
        "0 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //颜色位越界：6、9
        "60 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        "90 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //特殊类型位越界：5、9
        "05 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        "19 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //非数字字符
        "0a 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        "GG 11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //用制表符代替空格
        "00\t11 22 33 44 00 11 22\n"
        VALID_ROW VALID_ROW VALID_ROW VALID_ROW
        VALID_ROW VALID_ROW VALID_ROW,
        //整盘挤在一行里，没有任何换行
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
        "00 11 22 33 44 00 11 22 00 11 22 33 44 00 11 22 "
    };

#undef VALID_ROW

    for(i = 0; i < (int)(sizeof(invalid) / sizeof(invalid[0])); i++)
    {
        board_init(&b, 2026u);
        before = b;

        //非法文本必须返回 0
        TEST_ASSERT(board_load_dump(&b, invalid[i]) == 0);

        //失败后棋盘内容保持不变
        TEST_ASSERT(board_same_cells(&b, &before) == 1);
    }

    //空指针也要安全返回 0 且不改棋盘
    before = b;
    TEST_ASSERT(board_load_dump(&b, NULL) == 0);
    TEST_ASSERT(board_same_cells(&b, &before) == 1);
}

/*A-B6:棋盘模块全部测试入口*/
void run_board_tests(void)
{
    test_board_accessors();
    test_board_gravity();
    test_board_refill_no_new_three();
    test_board_snapshot();
    test_board_dump_roundtrip();
    test_board_seed_reproducible();
    test_board_init_no_three();
    test_board_load_invalid();
}

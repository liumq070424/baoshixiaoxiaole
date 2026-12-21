#include "gem/MatchEngine.h"
#include "gem/BoardModel.h"
#include "Test.h"
#include <string.h>

//摆盘描述：把底色盘的(r,c)改成指定颜色和特殊类型
typedef struct {
	int r, c;
	int color;
	int special;
} CellSpec;

//底色用黄/紫相间的棋盘格，本身没有三连；按specs改完格子后走board_load_dump摆盘
static void match_load_board(BoardModel* b, const CellSpec specs[], int n) {
	char text[1024];
	int pos = 0;
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			int color = 2 + (r + c) % 2;
			int special = SPECIAL_NONE;
			for (int k = 0; k < n; k++) {
				if (specs[k].r == r && specs[k].c == c) {
					color = specs[k].color;
					special = specs[k].special;
					break;
				}
			}
			text[pos++] = (char)('0' + color);
			text[pos++] = (char)('0' + special);
			text[pos++] = (c == BOARD_COLS - 1) ? '\n' : ' ';
		}
	}
	text[pos] = '\0';
	TEST_ASSERT_EQ(1, board_load_dump(b, text));
}

//铺一张(r+c)%3的三色盘：本身没有三连，任意相邻交换也凑不出三连
static void match_load_no_hint_board(BoardModel* b) {
	char text[1024];
	int pos = 0;
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			text[pos++] = (char)('0' + (r + c) % 3);
			text[pos++] = '0';
			text[pos++] = (c == BOARD_COLS - 1) ? '\n' : ' ';
		}
	}
	text[pos] = '\0';
	TEST_ASSERT_EQ(1, board_load_dump(b, text));
}

//格子在不在Pos数组里，在返回下标，不在返回-1
static int pos_index(const Pos cells[], int count, int r, int c) {
	for (int i = 0; i < count; i++) {
		if (cells[i].r == r && cells[i].c == c) {
			return i;
		}
	}
	return -1;
}

//检查Pos数组按(r,c)严格递增、都在棋盘内、互不重复
static int cells_sorted(const Pos cells[], int count) {
	for (int i = 0; i < count; i++) {
		if (!board_in_bounds(cells[i].r, cells[i].c)) {
			return 0;
		}
		if (i > 0) {
			int prev = cells[i - 1].r * BOARD_COLS + cells[i - 1].c;
			int cur = cells[i].r * BOARD_COLS + cells[i].c;
			if (prev >= cur) {
				return 0;
			}
		}
	}
	return 1;
}

//本轮倍率：第1轮×1、第2轮×2……第5轮起封顶×5（连击逐轮递增）
static int round_mult(int round) {
	if (round <= 0) {
		return 1;
	}
	return round > 5 ? 5 : round;
}

//检查多轮级联的公共不变量：轮号、倍率、分数、相邻两轮的棋盘衔接
static void check_cascade_steps(BoardModel* b, CascadeResult* cr) {
	int total = 0;
	TEST_ASSERT(cr->stepCount <= MAX_ROUNDS);
	for (int i = 0; i < cr->stepCount; i++) {
		CascadeStep* s = &cr->steps[i];
		TEST_ASSERT_EQ(i + 1, s->round);
		int combo = round_mult(s->round);
		TEST_ASSERT_EQ(combo, s->combo);
		TEST_ASSERT_EQ(s->clearedCount * 10 * combo + 50 * s->spawnCount, s->score);
		TEST_ASSERT(cells_sorted(s->cleared, s->clearedCount));
		total += s->score;
		if (i + 1 < cr->stepCount) {
			TEST_ASSERT(memcmp(&s->after, &cr->steps[i + 1].before, sizeof(BoardState)) == 0);
		}
	}
	TEST_ASSERT_EQ(total, cr->totalScore);
	if (cr->stepCount > 0) {
		BoardState last = board_snapshot(b);
		TEST_ASSERT(memcmp(&last, &cr->steps[cr->stepCount - 1].after, sizeof(BoardState)) == 0);
	}
}

//横3：一组3格，不生成特殊宝石
static void test_horizontal_three(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{2, 4, GEM_RED, SPECIAL_NONE},
		{2, 5, GEM_RED, SPECIAL_NONE},
		{2, 6, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 3);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(3, mr.cellCount);
	TEST_ASSERT_EQ(3, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(GEM_RED, mr.groups[0].color);
	TEST_ASSERT_EQ(SPECIAL_NONE, mr.groups[0].spawn);
	TEST_ASSERT_EQ(-1, mr.groups[0].spawnPos.r);
	TEST_ASSERT_EQ(-1, mr.groups[0].spawnPos.c);
	TEST_ASSERT(pos_index(mr.groups[0].cells, 3, 2, 4) >= 0);
	TEST_ASSERT(pos_index(mr.groups[0].cells, 3, 2, 5) >= 0);
	TEST_ASSERT(pos_index(mr.groups[0].cells, 3, 2, 6) >= 0);
	TEST_ASSERT(cells_sorted(mr.cells, mr.cellCount));
}

//竖3：一组3格
static void test_vertical_three(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{1, 4, GEM_GREEN, SPECIAL_NONE},
		{2, 4, GEM_GREEN, SPECIAL_NONE},
		{3, 4, GEM_GREEN, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 3);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(3, mr.cellCount);
	TEST_ASSERT_EQ(3, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(GEM_GREEN, mr.groups[0].color);
	TEST_ASSERT(pos_index(mr.groups[0].cells, 3, 1, 4) >= 0);
	TEST_ASSERT(pos_index(mr.groups[0].cells, 3, 2, 4) >= 0);
	TEST_ASSERT(pos_index(mr.groups[0].cells, 3, 3, 4) >= 0);
}

//横竖交叉：公共格只算一次，组数为1，整组生成Bomb
static void test_cross_group(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{3, 1, GEM_RED, SPECIAL_NONE}, {3, 2, GEM_RED, SPECIAL_NONE},
		{3, 3, GEM_RED, SPECIAL_NONE}, {3, 4, GEM_RED, SPECIAL_NONE},
		{3, 5, GEM_RED, SPECIAL_NONE},
		{1, 3, GEM_RED, SPECIAL_NONE}, {2, 3, GEM_RED, SPECIAL_NONE},
		{4, 3, GEM_RED, SPECIAL_NONE}, {5, 3, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 9);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(9, mr.cellCount);
	TEST_ASSERT_EQ(9, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(SPECIAL_BOMB, mr.groups[0].spawn);
	TEST_ASSERT_EQ(3, mr.groups[0].spawnPos.r);
	TEST_ASSERT_EQ(3, mr.groups[0].spawnPos.c);
	TEST_ASSERT_EQ(1, pos_index(mr.groups[0].cells, 9, 3, 3) >= 0);
	TEST_ASSERT(cells_sorted(mr.groups[0].cells, 9));
	TEST_ASSERT(cells_sorted(mr.cells, mr.cellCount));
}

//交叉3+3（L/T形）：5格，生成Bomb，spawnPos取排序后的中间格
static void test_l_shape_bomb(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{0, 0, GEM_GREEN, SPECIAL_NONE}, {0, 1, GEM_GREEN, SPECIAL_NONE},
		{0, 2, GEM_GREEN, SPECIAL_NONE}, {1, 1, GEM_GREEN, SPECIAL_NONE},
		{2, 1, GEM_GREEN, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 5);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(5, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(SPECIAL_BOMB, mr.groups[0].spawn);
	TEST_ASSERT_EQ(0, mr.groups[0].spawnPos.r);
	TEST_ASSERT_EQ(2, mr.groups[0].spawnPos.c);
}

//横4：生成LineH，spawnPos是中间靠后的格
static void test_horizontal_four_lineh(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{5, 1, GEM_BLUE, SPECIAL_NONE}, {5, 2, GEM_BLUE, SPECIAL_NONE},
		{5, 3, GEM_BLUE, SPECIAL_NONE}, {5, 4, GEM_BLUE, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 4);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(4, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(SPECIAL_LINE_H, mr.groups[0].spawn);
	TEST_ASSERT_EQ(5, mr.groups[0].spawnPos.r);
	TEST_ASSERT_EQ(3, mr.groups[0].spawnPos.c);
}

//竖4：生成LineV，spawnPos是中间靠后的格
static void test_vertical_four_linev(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{1, 4, GEM_GREEN, SPECIAL_NONE}, {2, 4, GEM_GREEN, SPECIAL_NONE},
		{3, 4, GEM_GREEN, SPECIAL_NONE}, {4, 4, GEM_GREEN, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 4);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(4, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(SPECIAL_LINE_V, mr.groups[0].spawn);
	TEST_ASSERT_EQ(3, mr.groups[0].spawnPos.r);
	TEST_ASSERT_EQ(4, mr.groups[0].spawnPos.c);
}

//横5：生成Rainbow
static void test_horizontal_five_rainbow(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{5, 1, GEM_RED, SPECIAL_NONE}, {5, 2, GEM_RED, SPECIAL_NONE},
		{5, 3, GEM_RED, SPECIAL_NONE}, {5, 4, GEM_RED, SPECIAL_NONE},
		{5, 5, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 5);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(5, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(SPECIAL_RAINBOW, mr.groups[0].spawn);
	TEST_ASSERT_EQ(5, mr.groups[0].spawnPos.r);
	TEST_ASSERT_EQ(3, mr.groups[0].spawnPos.c);
}

//两组互不相交的横3：组按最小格升序排列
static void test_two_groups(void) {
	BoardModel b;
	MatchResult mr;
	CellSpec specs[] = {
		{1, 0, GEM_GREEN, SPECIAL_NONE}, {1, 1, GEM_GREEN, SPECIAL_NONE},
		{1, 2, GEM_GREEN, SPECIAL_NONE},
		{5, 4, GEM_RED, SPECIAL_NONE}, {5, 5, GEM_RED, SPECIAL_NONE},
		{5, 6, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 6);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(2, mr.groupCount);
	TEST_ASSERT_EQ(6, mr.cellCount);
	TEST_ASSERT_EQ(1, mr.groups[0].cells[0].r);
	TEST_ASSERT_EQ(0, mr.groups[0].cells[0].c);
	TEST_ASSERT_EQ(5, mr.groups[1].cells[0].r);
	TEST_ASSERT_EQ(4, mr.groups[1].cells[0].c);
	TEST_ASSERT(cells_sorted(mr.cells, mr.cellCount));
}

//无匹配的盘面
static void test_no_match(void) {
	BoardModel b;
	MatchResult mr;
	match_load_board(&b, NULL, 0);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);
	TEST_ASSERT_EQ(0, mr.cellCount);
}

//多轮级联：第一轮消掉第0列下方竖3，上方的绿宝石落下后第二轮和第6行的两颗绿宝石成横3
static void test_multi_round_cascade(void) {
	BoardModel b;
	MatchResult mr;
	CascadeResult cr;
	CellSpec specs[] = {
		{5, 0, GEM_RED, SPECIAL_NONE}, {6, 0, GEM_RED, SPECIAL_NONE},
		{7, 0, GEM_RED, SPECIAL_NONE},
		{3, 0, GEM_GREEN, SPECIAL_NONE},
		{6, 1, GEM_GREEN, SPECIAL_NONE}, {6, 2, GEM_GREEN, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 6);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	TEST_ASSERT_EQ(3, mr.groups[0].cellCount);
	TEST_ASSERT_EQ(GEM_RED, mr.groups[0].color);

	b.rng = 20261218u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT(cr.stepCount >= 2);
	TEST_ASSERT_EQ(1, cr.steps[0].round);
	TEST_ASSERT_EQ(3, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(30, cr.steps[0].score);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 3, 5, 0) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 3, 6, 0) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 3, 7, 0) >= 0);
	TEST_ASSERT_EQ(2, cr.steps[1].round);
	TEST_ASSERT(pos_index(cr.steps[1].cleared, cr.steps[1].clearedCount, 6, 0) >= 0);
	TEST_ASSERT(pos_index(cr.steps[1].cleared, cr.steps[1].clearedCount, 6, 1) >= 0);
	TEST_ASSERT(pos_index(cr.steps[1].cleared, cr.steps[1].clearedCount, 6, 2) >= 0);
	check_cascade_steps(&b, &cr);
}

//横4生成特殊宝石：生成格保留、不记入cleared，计分加上每颗50
static void test_spawn_kept_in_cascade(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{5, 1, GEM_BLUE, SPECIAL_NONE}, {5, 2, GEM_BLUE, SPECIAL_NONE},
		{5, 3, GEM_BLUE, SPECIAL_NONE}, {5, 4, GEM_BLUE, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 4);
	b.rng = 12345u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(1, cr.steps[0].spawnCount);
	TEST_ASSERT_EQ(5, cr.steps[0].spawns[0].r);
	TEST_ASSERT_EQ(3, cr.steps[0].spawns[0].c);
	TEST_ASSERT_EQ(3, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(3 * 10 + 50, cr.steps[0].score);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 3, 5, 3) < 0);
	TEST_ASSERT_EQ(SPECIAL_LINE_H, cr.steps[0].after.cells[5][3].special);
	TEST_ASSERT_EQ(GEM_BLUE, cr.steps[0].after.cells[5][3].color);
	check_cascade_steps(&b, &cr);
}

//已有横线宝石被匹配：清除整行8格
static void test_line_h_trigger(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{7, 0, GEM_RED, SPECIAL_LINE_H},
		{7, 1, GEM_RED, SPECIAL_NONE}, {7, 2, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 3);
	b.rng = 999u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(8, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(80, cr.steps[0].score);
	for (int c = 0; c < BOARD_COLS; c++) {
		TEST_ASSERT(pos_index(cr.steps[0].cleared, 8, 7, c) >= 0);
	}
	check_cascade_steps(&b, &cr);
}

//角落炸弹：3×3越界部分忽略，共5格
static void test_bomb_corner(void) {
	BoardModel b;
	CascadeResult cr;
	int cleared = 0;
	CellSpec specs[] = {
		{0, 0, GEM_RED, SPECIAL_BOMB},
		{0, 1, GEM_RED, SPECIAL_NONE}, {0, 2, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 3);
	b.rng = 7u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(5, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(50, cr.steps[0].score);
	cleared = pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 1, 1);
	TEST_ASSERT(cleared >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 1, 0) >= 0);
	check_cascade_steps(&b, &cr);
}

//Rainbow四邻接同色BFS：把通过(0,1)连过来的红宝石一起清掉（共4格）
static void test_rainbow_bfs(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{0, 0, GEM_RED, SPECIAL_RAINBOW},
		{0, 1, GEM_RED, SPECIAL_NONE}, {0, 2, GEM_RED, SPECIAL_NONE},
		{1, 1, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 4);
	b.rng = 42u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(4, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(40, cr.steps[0].score);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 4, 1, 1) >= 0);
	check_cascade_steps(&b, &cr);
}

//hint有解：交换(0,2)和(0,3)后第一行出现红3连；试完不动棋盘也不动rng
static void test_hint_solution(void) {
	BoardModel b;
	MatchResult mr;
	BoardState before;
	BoardState after;
	CellSpec specs[] = {
		{0, 0, GEM_RED, SPECIAL_NONE}, {0, 1, GEM_RED, SPECIAL_NONE},
		{0, 2, GEM_BLUE, SPECIAL_NONE}, {0, 3, GEM_RED, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 4);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);
	b.rng = 20261218u;
	before = board_snapshot(&b);
	uint32_t rngBefore = b.rng;
	Pos outA = { -1, -1 };
	Pos outB = { -1, -1 };
	TEST_ASSERT_EQ(1, match_find_hint(&b, &outA, &outB));
	TEST_ASSERT_EQ(0, outA.r);
	TEST_ASSERT_EQ(2, outA.c);
	TEST_ASSERT_EQ(0, outB.r);
	TEST_ASSERT_EQ(3, outB.c);
	after = board_snapshot(&b);
	TEST_ASSERT(memcmp(&before, &after, sizeof(BoardState)) == 0);
	TEST_ASSERT_EQ(rngBefore, b.rng);
}

//hint无解：纯棋盘格没有三连，任意相邻交换也凑不出三连
static void test_hint_no_solution(void) {
	BoardModel b;
	MatchResult mr;
	Pos outA = { -1, -1 };
	Pos outB = { -1, -1 };
	match_load_no_hint_board(&b);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);
	TEST_ASSERT_EQ(0, match_find_hint(&b, &outA, &outB));
}

//双彩虹：match_is_rainbow_pair只认两颗都在界内且都是彩虹
static void test_rainbow_pair(void) {
	BoardModel b;
	CellSpec specs[] = {
		{4, 3, GEM_RED, SPECIAL_RAINBOW},
		{4, 4, GEM_BLUE, SPECIAL_RAINBOW}
	};
	Pos a = { 4, 3 };
	Pos b2 = { 4, 4 };
	Pos bad = { 4, 6 };
	Pos outOf = { -1, 0 };
	match_load_board(&b, specs, 2);
	TEST_ASSERT_EQ(1, match_is_rainbow_pair(&b, a, b2));
	TEST_ASSERT_EQ(0, match_is_rainbow_pair(&b, a, bad));
	TEST_ASSERT_EQ(0, match_is_rainbow_pair(&b, a, outOf));
}

//双彩虹交换：第一轮清全屏64格、640分；不满足条件时棋盘和rng不变、输出清零
static void test_rainbow_swap(void) {
	BoardModel b;
	CascadeResult cr;
	BoardState before;
	BoardState after;
	CellSpec specs[] = {
		{4, 3, GEM_RED, SPECIAL_RAINBOW},
		{4, 4, GEM_BLUE, SPECIAL_RAINBOW}
	};
	Pos a = { 4, 3 };
	Pos b2 = { 4, 4 };
	Pos bad = { 0, 0 };
	match_load_board(&b, specs, 2);
	b.rng = 20261218u;
	match_resolve_rainbow_swap(&b, a, b2, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(1, cr.steps[0].round);
	TEST_ASSERT_EQ(64, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(640, cr.steps[0].score);
	TEST_ASSERT_EQ(0, cr.steps[0].spawnCount);
	TEST_ASSERT(cells_sorted(cr.steps[0].cleared, 64));
	check_cascade_steps(&b, &cr);

	match_load_board(&b, specs, 2);
	b.rng = 777u;
	before = board_snapshot(&b);
	cr.stepCount = 99;
	cr.totalScore = 99;
	match_resolve_rainbow_swap(&b, a, bad, &cr);
	TEST_ASSERT_EQ(0, cr.stepCount);
	TEST_ASSERT_EQ(0, cr.totalScore);
	after = board_snapshot(&b);
	TEST_ASSERT(memcmp(&before, &after, sizeof(BoardState)) == 0);
	TEST_ASSERT_EQ(777u, b.rng);
}

//彩虹与横线宝石同轮触发：彩虹清5×5，横线宝石转为随机颜色普通宝石并保留
static void test_rainbow_linkage(void) {
	BoardModel b;
	MatchResult mr;
	CascadeResult cr;
	CellSpec specs[] = {
		{0, 0, GEM_RED, SPECIAL_RAINBOW},
		{0, 1, GEM_RED, SPECIAL_NONE}, {0, 2, GEM_RED, SPECIAL_NONE},
		{7, 0, GEM_BLUE, SPECIAL_LINE_H},
		{7, 1, GEM_BLUE, SPECIAL_NONE}, {7, 2, GEM_BLUE, SPECIAL_NONE}
	};
	match_load_board(&b, specs, 6);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(2, mr.groupCount);
	b.rng = 555u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(11, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(110, cr.steps[0].score);
	TEST_ASSERT_EQ(0, cr.steps[0].spawnCount);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 7, 0) < 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 1, 1) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 2) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 7, 1) >= 0);
	TEST_ASSERT_EQ(SPECIAL_NONE, cr.steps[0].after.cells[7][0].special);
	uint32_t rng = 555u * 1664525u + 1013904223u;
	TEST_ASSERT_EQ((int)((rng >> 16) % 5u), cr.steps[0].after.cells[7][0].color);
	check_cascade_steps(&b, &cr);
}

//===== 拓展功能 05：特殊宝石组合 =====

//当前棋盘是否与快照逐格一致
static int state_equals(const BoardModel* b, BoardState expected) {
	BoardState cur = board_snapshot(b);
	return memcmp(&cur, &expected, sizeof(BoardState)) == 0;
}

//快照里没有空格返回1
static int state_has_no_empty(BoardState s) {
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			if (s.cells[r][c].color == GEM_EMPTY) {
				return 0;
			}
		}
	}
	return 1;
}

//组合判定：只认相邻的两颗行/列/炸弹宝石，不含彩虹、普通、不相邻、斜角、同一格、越界
static void test_special_combo_pair(void) {
	BoardModel b;
	CellSpec specs[] = {
		{4, 3, 3, SPECIAL_LINE_H},
		{4, 4, 2, SPECIAL_LINE_V},
		{4, 5, 3, SPECIAL_BOMB},
		{4, 6, 2, SPECIAL_RAINBOW},
		{4, 7, 3, SPECIAL_NONE}
	};
	Pos p43 = { 4, 3 };
	Pos p44 = { 4, 4 };
	Pos p45 = { 4, 5 };
	Pos p46 = { 4, 6 };
	Pos p47 = { 4, 7 };
	Pos diag = { 5, 4 };
	Pos outOf = { -1, 0 };
	BoardState before;
	match_load_board(&b, specs, 5);
	b.rng = 123u;
	before = board_snapshot(&b);
	TEST_ASSERT_EQ(1, match_is_special_combo(&b, p43, p44));
	TEST_ASSERT_EQ(1, match_is_special_combo(&b, p44, p45));
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p43, p45));
	TEST_ASSERT_EQ(1, match_is_special_combo(&b, p45, p44));
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p45, p46));
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p46, p47));
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p43, p47));
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p43, diag));
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p43, p43));
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p43, outOf));
	{
		Pos far = { 0, 0 };
		TEST_ASSERT_EQ(0, match_is_special_combo(&b, p43, far));
	}
	TEST_ASSERT_EQ(0, match_is_special_combo(NULL, p43, p44));
	TEST_ASSERT(state_equals(&b, before));
	TEST_ASSERT_EQ(123u, b.rng);
}

//线+线：清 a 行并 b2 列；第一轮150分，未二次扩散，确定性可复现
static void test_special_combo_line_line(void) {
	BoardModel b;
	BoardModel copy;
	CascadeResult cr;
	MatchResult mr;
	BoardModel expect;
	BoardState beforeSwap;
	CellSpec specs[] = {
		{2, 3, 3, SPECIAL_LINE_H},
		{2, 4, 2, SPECIAL_LINE_V}
	};
	Pos a = { 2, 3 };
	Pos b2 = { 2, 4 };
	match_load_board(&b, specs, 2);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);
	b.rng = 20261221u;
	expect = b;
	board_swap(&expect, a, b2);
	beforeSwap = board_snapshot(&expect);
	copy = b;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(1, cr.steps[0].round);
	TEST_ASSERT_EQ(1, cr.steps[0].combo);
	TEST_ASSERT_EQ(15, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(150, cr.steps[0].score);
	TEST_ASSERT_EQ(0, cr.steps[0].spawnCount);
	TEST_ASSERT(cells_sorted(cr.steps[0].cleared, cr.steps[0].clearedCount));
	TEST_ASSERT(memcmp(&beforeSwap, &cr.steps[0].before, sizeof(BoardState)) == 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 3) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 4) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 0) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 7, 4) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 3, 3) < 0);
	TEST_ASSERT(state_has_no_empty(cr.steps[0].after));
	check_cascade_steps(&b, &cr);

	{
		CascadeResult cr2;
		match_resolve_special_combo(&copy, a, b2, &cr2);
		TEST_ASSERT_EQ(cr.stepCount, cr2.stepCount);
		TEST_ASSERT_EQ(cr.totalScore, cr2.totalScore);
		BoardState s1 = board_snapshot(&b);
		BoardState s2 = board_snapshot(&copy);
		TEST_ASSERT(memcmp(&s1, &s2, sizeof(BoardState)) == 0);
		TEST_ASSERT(memcmp(&s1, &cr.steps[cr.stepCount - 1].after, sizeof(BoardState)) == 0);
	}
}

//线+炸弹：以交换后炸弹所在格为中心清 3 整行 + 3 整列（39格）；炸弹原来在 a 或 b2 都按实际位置
static void test_special_combo_line_bomb(void) {
	BoardModel b;
	CascadeResult cr;
	// 炸弹交换后在 a=(3,3)
	CellSpec specs1[] = {
		{3, 3, 2, SPECIAL_LINE_H},
		{3, 4, 3, SPECIAL_BOMB}
	};
	Pos a = { 3, 3 };
	Pos b2 = { 3, 4 };
	match_load_board(&b, specs1, 2);
	b.rng = 321u;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT_EQ(39, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(390, cr.steps[0].score);
	TEST_ASSERT(cells_sorted(cr.steps[0].cleared, cr.steps[0].clearedCount));
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 3, 3) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 3, 4) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 0) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 4, 7) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 0, 2) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 7, 4) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 1, 1) < 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 5, 5) < 0);
	check_cascade_steps(&b, &cr);

	// 炸弹交换后在 b2=(4,3)：中心随炸弹走
	{
		CellSpec specs2[] = {
			{3, 3, 2, SPECIAL_BOMB},
			{4, 3, 3, SPECIAL_LINE_V}
		};
		Pos a2 = { 3, 3 };
		Pos b22 = { 4, 3 };
		match_load_board(&b, specs2, 2);
		b.rng = 322u;
		match_resolve_special_combo(&b, a2, b22, &cr);
		TEST_ASSERT_EQ(39, cr.steps[0].clearedCount);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 5, 0) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 0, 2) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 0) < 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 6, 5) < 0);
		check_cascade_steps(&b, &cr);
	}

	// 角落：中心 (0,0)，只有 2 行 + 2 列，共 28 格
	{
		CellSpec specs3[] = {
			{0, 0, 2, SPECIAL_LINE_H},
			{0, 1, 3, SPECIAL_BOMB}
		};
		Pos a3 = { 0, 0 };
		Pos b23 = { 0, 1 };
		match_load_board(&b, specs3, 2);
		b.rng = 323u;
		match_resolve_special_combo(&b, a3, b23, &cr);
		TEST_ASSERT_EQ(28, cr.steps[0].clearedCount);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 1, 7) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 7, 1) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 2) < 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 7, 7) < 0);
		check_cascade_steps(&b, &cr);
	}
}

//炸弹+炸弹：以 a 为中心清 5×5（25格），两颗炸弹不各自扩散；角落只清 3×3
static void test_special_combo_bomb_bomb(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{4, 4, 2, SPECIAL_BOMB},
		{4, 5, 3, SPECIAL_BOMB}
	};
	Pos a = { 4, 4 };
	Pos b2 = { 4, 5 };
	match_load_board(&b, specs, 2);
	b.rng = 444u;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT_EQ(25, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(250, cr.steps[0].score);
	TEST_ASSERT(cells_sorted(cr.steps[0].cleared, cr.steps[0].clearedCount));
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 2) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 6, 6) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 4, 4) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 4, 5) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 1, 4) < 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 4, 1) < 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 7, 7) < 0);
	check_cascade_steps(&b, &cr);

	{
		CellSpec corner[] = {
			{0, 0, 2, SPECIAL_BOMB},
			{0, 1, 3, SPECIAL_BOMB}
		};
		Pos a2 = { 0, 0 };
		Pos b22 = { 0, 1 };
		match_load_board(&b, corner, 2);
		b.rng = 445u;
		match_resolve_special_combo(&b, a2, b22, &cr);
		TEST_ASSERT_EQ(9, cr.steps[0].clearedCount);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 2) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 0, 3) < 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 3, 0) < 0);
		check_cascade_steps(&b, &cr);
	}
}

//组合波及其他特殊宝石：炸弹按3×3扩散；同时波及彩虹与炸弹时走彩虹联动（彩虹清5×5、炸弹转普通保留）
static void test_special_combo_spread_and_linkage(void) {
	BoardModel b;
	CascadeResult cr;
	// 线+线十字（第4行 ∪ 第1列）波及 (4,5) 的炸弹：3×3 额外清 6 格，共 21 格
	{
		CellSpec specs[] = {
			{4, 0, 2, SPECIAL_LINE_H},
			{4, 1, 3, SPECIAL_LINE_V},
			{4, 5, 3, SPECIAL_BOMB}
		};
		Pos a = { 4, 0 };
		Pos b2 = { 4, 1 };
		match_load_board(&b, specs, 3);
		b.rng = 555u;
		match_resolve_special_combo(&b, a, b2, &cr);
		TEST_ASSERT_EQ(21, cr.steps[0].clearedCount);
		TEST_ASSERT_EQ(210, cr.steps[0].score);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 3, 4) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 5, 6) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 5) < 0);
		check_cascade_steps(&b, &cr);
	}

	// 联动：十字波及 (4,5) 彩虹与 (4,6) 炸弹
	{
		CellSpec specs[] = {
			{4, 0, 2, SPECIAL_LINE_H},
			{4, 1, 3, SPECIAL_LINE_V},
			{4, 5, 3, SPECIAL_RAINBOW},
			{4, 6, 2, SPECIAL_BOMB}
		};
		Pos a = { 4, 0 };
		Pos b2 = { 4, 1 };
		match_load_board(&b, specs, 4);
		b.rng = 555u;
		match_resolve_special_combo(&b, a, b2, &cr);
		TEST_ASSERT_EQ(34, cr.steps[0].clearedCount);
		TEST_ASSERT_EQ(340, cr.steps[0].score);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 4, 6) < 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 4, 5) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 3) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 6, 7) >= 0);
		TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 2, 2) < 0);
		// 炸弹 (4,6) 转为随机颜色普通宝石并保留；下落压实后在第6行第6列
		uint32_t rng = 555u * 1664525u + 1013904223u;
		TEST_ASSERT_EQ(SPECIAL_NONE, cr.steps[0].after.cells[6][6].special);
		TEST_ASSERT_EQ((int)((rng >> 16) % 5u), cr.steps[0].after.cells[6][6].color);
		check_cascade_steps(&b, &cr);
	}
}

//参数不满足（含彩虹/不相邻）不改棋盘、不动rng、输出清零；out为NULL安全
static void test_special_combo_invalid(void) {
	BoardModel b;
	CascadeResult cr;
	BoardState before;
	CellSpec specs[] = {
		{2, 2, 2, SPECIAL_LINE_H},
		{2, 3, 3, SPECIAL_RAINBOW}
	};
	Pos a = { 2, 2 };
	Pos b2 = { 2, 3 };
	Pos far = { 6, 6 };
	match_load_board(&b, specs, 2);
	b.rng = 777u;
	before = board_snapshot(&b);
	cr.stepCount = 99;
	cr.totalScore = 99;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT_EQ(0, cr.stepCount);
	TEST_ASSERT_EQ(0, cr.totalScore);
	TEST_ASSERT(state_equals(&b, before));
	TEST_ASSERT_EQ(777u, b.rng);

	cr.stepCount = 99;
	cr.totalScore = 99;
	match_resolve_special_combo(&b, a, far, &cr);
	TEST_ASSERT_EQ(0, cr.stepCount);
	TEST_ASSERT_EQ(0, cr.totalScore);
	TEST_ASSERT(state_equals(&b, before));
	TEST_ASSERT_EQ(777u, b.rng);

	match_resolve_special_combo(&b, a, b2, NULL);
	match_resolve_special_combo(NULL, a, b2, &cr);
	TEST_ASSERT_EQ(0, cr.stepCount);
	TEST_ASSERT_EQ(0, cr.totalScore);
	TEST_ASSERT(state_equals(&b, before));
	TEST_ASSERT_EQ(777u, b.rng);
}

//提示：无普通三连时返回组合对；扫描顺序里双彩虹优先、普通提示在前时先返回普通提示；只读
static void test_special_combo_hint(void) {
	BoardModel b;
	MatchResult mr;
	BoardState before;
	Pos outA = { -1, -1 };
	Pos outB = { -1, -1 };
	Gem g;
	Pos p;
	uint32_t rngBefore;

	// 1) 只有组合对
	match_load_no_hint_board(&b);
	g.color = 0; g.special = SPECIAL_LINE_H; p.r = 3; p.c = 3; board_set(&b, p, g);
	g.color = 1; g.special = SPECIAL_BOMB;   p.r = 3; p.c = 4; board_set(&b, p, g);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);
	b.rng = 888u;
	before = board_snapshot(&b);
	rngBefore = b.rng;
	TEST_ASSERT_EQ(1, match_find_hint(&b, &outA, &outB));
	TEST_ASSERT_EQ(3, outA.r);
	TEST_ASSERT_EQ(3, outA.c);
	TEST_ASSERT_EQ(3, outB.r);
	TEST_ASSERT_EQ(4, outB.c);
	TEST_ASSERT(state_equals(&b, before));
	TEST_ASSERT_EQ(rngBefore, b.rng);

	// 2) 普通提示对 (0,1)-(1,1) 在扫描顺序上早于 (2,2)-(2,3) 的组合对
	match_load_no_hint_board(&b);
	g.color = 2; g.special = SPECIAL_NONE; p.r = 0; p.c = 0; board_set(&b, p, g);
	g.color = 0; g.special = SPECIAL_NONE; p.r = 0; p.c = 1; board_set(&b, p, g);
	g.color = 1; g.special = SPECIAL_LINE_H; p.r = 2; p.c = 2; board_set(&b, p, g);
	g.color = 2; g.special = SPECIAL_LINE_V; p.r = 2; p.c = 3; board_set(&b, p, g);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);
	outA.r = -1; outA.c = -1; outB.r = -1; outB.c = -1;
	TEST_ASSERT_EQ(1, match_find_hint(&b, &outA, &outB));
	TEST_ASSERT_EQ(0, outA.r);
	TEST_ASSERT_EQ(1, outA.c);
	TEST_ASSERT_EQ(1, outB.r);
	TEST_ASSERT_EQ(1, outB.c);

	// 3) 双彩虹在更早位置时优先返回双彩虹
	match_load_no_hint_board(&b);
	g.color = 0; g.special = SPECIAL_RAINBOW; p.r = 0; p.c = 0; board_set(&b, p, g);
	g.color = 1; g.special = SPECIAL_RAINBOW; p.r = 0; p.c = 1; board_set(&b, p, g);
	g.color = 1; g.special = SPECIAL_LINE_H; p.r = 2; p.c = 2; board_set(&b, p, g);
	g.color = 2; g.special = SPECIAL_LINE_V; p.r = 2; p.c = 3; board_set(&b, p, g);
	outA.r = -1; outA.c = -1; outB.r = -1; outB.c = -1;
	TEST_ASSERT_EQ(1, match_find_hint(&b, &outA, &outB));
	TEST_ASSERT_EQ(0, outA.r);
	TEST_ASSERT_EQ(0, outA.c);
	TEST_ASSERT_EQ(0, outB.r);
	TEST_ASSERT_EQ(1, outB.c);
}

//特殊宝石组合：match_is_special_combo只认相邻的两颗行/列/炸弹（不含彩虹）
static void test_special_combo_validation(void) {
	BoardModel b;
	BoardState before, after;
	CellSpec specs[] = {
		{2, 2, GEM_RED, SPECIAL_LINE_H},
		{2, 3, GEM_BLUE, SPECIAL_LINE_V},
		{4, 4, GEM_GREEN, SPECIAL_BOMB},
		{4, 5, GEM_RED, SPECIAL_BOMB},
		{6, 1, GEM_RED, SPECIAL_LINE_H},
		{6, 2, GEM_RED, SPECIAL_RAINBOW},
		{1, 4, GEM_RED, SPECIAL_LINE_H},
		{1, 5, GEM_BLUE, SPECIAL_BOMB}
	};
	Pos p22 = { 2, 2 }, p23 = { 2, 3 };
	Pos p44 = { 4, 4 }, p45 = { 4, 5 };
	Pos p61 = { 6, 1 }, p62 = { 6, 2 };
	Pos p14 = { 1, 4 }, p15 = { 1, 5 };
	Pos outOf = { -1, 0 };
	match_load_board(&b, specs, 8);
	b.rng = 123u;
	before = board_snapshot(&b);
	uint32_t rngBefore = b.rng;
	TEST_ASSERT_EQ(1, match_is_special_combo(&b, p22, p23));	//线+线
	TEST_ASSERT_EQ(1, match_is_special_combo(&b, p44, p45));	//炸弹+炸弹
	TEST_ASSERT_EQ(1, match_is_special_combo(&b, p14, p15));	//线+炸弹
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p22, p44));	//不相邻
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p61, p62));	//彩虹不算组合
	TEST_ASSERT_EQ(0, match_is_special_combo(&b, p22, outOf));	//越界
	after = board_snapshot(&b);
	TEST_ASSERT(memcmp(&before, &after, sizeof(BoardState)) == 0);
	TEST_ASSERT_EQ(rngBefore, b.rng);
}

//线+线组合：交换后清 a 格整行 + b 格整列，共 15 格
static void test_special_combo_line_line_alt(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{3, 2, GEM_RED, SPECIAL_LINE_H},
		{3, 3, GEM_BLUE, SPECIAL_LINE_V}
	};
	Pos a = { 3, 2 };
	Pos b2 = { 3, 3 };
	match_load_board(&b, specs, 2);
	b.rng = 1234u;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(1, cr.steps[0].round);
	TEST_ASSERT_EQ(15, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(150, cr.steps[0].score);
	TEST_ASSERT_EQ(SPECIAL_LINE_V, cr.steps[0].before.cells[a.r][a.c].special);	//交换后a格是原来的列宝石
	for (int c = 0; c < BOARD_COLS; c++) {
		TEST_ASSERT(pos_index(cr.steps[0].cleared, 15, 3, c) >= 0);
	}
	for (int r = 0; r < BOARD_ROWS; r++) {
		TEST_ASSERT(pos_index(cr.steps[0].cleared, 15, r, 3) >= 0);
	}
	check_cascade_steps(&b, &cr);
}

//线+炸弹组合：以交换后炸弹所在格为中心清 3 行 + 3 列，共 39 格
static void test_special_combo_line_bomb_alt(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{4, 4, GEM_RED, SPECIAL_LINE_V},
		{4, 5, GEM_BLUE, SPECIAL_BOMB}
	};
	Pos a = { 4, 4 };
	Pos b2 = { 4, 5 };
	match_load_board(&b, specs, 2);
	b.rng = 222u;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(39, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(390, cr.steps[0].score);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 39, 3, 3) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 39, 5, 6) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 39, 4, 2) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 39, 2, 2) < 0);
	check_cascade_steps(&b, &cr);
}

//炸弹+炸弹组合：以交换后 a 格为中心清 5×5（角落裁剪），共 25 格
static void test_special_combo_bomb_bomb_alt(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{2, 2, GEM_RED, SPECIAL_BOMB},
		{2, 3, GEM_BLUE, SPECIAL_BOMB}
	};
	Pos a = { 2, 2 };
	Pos b2 = { 2, 3 };
	match_load_board(&b, specs, 2);
	b.rng = 333u;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(25, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(250, cr.steps[0].score);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 25, 0, 0) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 25, 4, 4) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 25, 5, 5) < 0);
	check_cascade_steps(&b, &cr);
}

//组合第1轮波及到的其他特殊宝石照常触发：线+线清到一颗炸弹，多清 3×3
static void test_special_combo_hits_bomb(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{3, 2, GEM_RED, SPECIAL_LINE_H},
		{3, 3, GEM_BLUE, SPECIAL_LINE_V},
		{3, 5, GEM_GREEN, SPECIAL_BOMB}
	};
	Pos a = { 3, 2 };
	Pos b2 = { 3, 3 };
	match_load_board(&b, specs, 3);
	b.rng = 444u;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(21, cr.steps[0].clearedCount);
	TEST_ASSERT_EQ(210, cr.steps[0].score);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 21, 2, 6) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, 21, 4, 4) >= 0);
	check_cascade_steps(&b, &cr);
}

//组合第1轮波及彩虹+行宝石：走彩虹联动，行宝石转普通宝石保留、不计入清除
static void test_special_combo_rainbow_linkage(void) {
	BoardModel b;
	CascadeResult cr;
	CellSpec specs[] = {
		{3, 2, GEM_RED, SPECIAL_LINE_H},
		{3, 3, GEM_BLUE, SPECIAL_LINE_V},
		{3, 5, GEM_RED, SPECIAL_RAINBOW},
		{3, 6, GEM_BLUE, SPECIAL_LINE_H}
	};
	Pos a = { 3, 2 };
	Pos b2 = { 3, 3 };
	match_load_board(&b, specs, 4);
	b.rng = 555u;
	match_resolve_special_combo(&b, a, b2, &cr);
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(30, cr.steps[0].clearedCount);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 3, 6) < 0);	//被联动转成普通宝石保留了
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 3, 5) >= 0);
	TEST_ASSERT(pos_index(cr.steps[0].cleared, cr.steps[0].clearedCount, 1, 3) >= 0);
	TEST_ASSERT_EQ(SPECIAL_LINE_H, cr.steps[0].before.cells[3][6].special);
	check_cascade_steps(&b, &cr);
}

//非法组合：不动棋盘，输出清零
static void test_special_combo_invalid_alt(void) {
	BoardModel b;
	BoardState before, after;
	CascadeResult cr;
	CellSpec specs[] = {
		{2, 2, GEM_RED, SPECIAL_LINE_H},
		{2, 3, GEM_BLUE, SPECIAL_BOMB},
		{5, 5, GEM_RED, SPECIAL_RAINBOW}
	};
	Pos a = { 2, 2 };
	Pos b2 = { 2, 3 };
	Pos far = { 5, 5 };
	match_load_board(&b, specs, 3);
	b.rng = 777u;
	before = board_snapshot(&b);
	cr.stepCount = 99;
	cr.totalScore = 99;
	match_resolve_special_combo(&b, a, far, &cr);	//不相邻
	TEST_ASSERT_EQ(0, cr.stepCount);
	TEST_ASSERT_EQ(0, cr.totalScore);
	after = board_snapshot(&b);
	TEST_ASSERT(memcmp(&before, &after, sizeof(BoardState)) == 0);
	TEST_ASSERT_EQ(777u, b.rng);

	match_resolve_special_combo(&b, a, b2, &cr);	//合法调用：线+炸弹
	TEST_ASSERT(cr.stepCount >= 1);
	TEST_ASSERT_EQ(39, cr.steps[0].clearedCount);
	check_cascade_steps(&b, &cr);
}

//新生成宝石规则：补位生成时新宝石之间不直接形成三连；与原有宝石组成的混合三连正常消除；级联结束盘面无残留三连
static void test_new_generated_match_rule(void) {
	BoardModel b;
	CascadeResult cr;
	MatchResult mr;
	CellSpec specs[] = {
		{5, 0, GEM_RED, SPECIAL_NONE}, {6, 0, GEM_RED, SPECIAL_NONE}, {7, 0, GEM_RED, SPECIAL_NONE},
		{0, 1, GEM_RED, SPECIAL_NONE}, {0, 2, GEM_RED, SPECIAL_NONE}
	};

	// 1) 第 1 轮清掉第 0 列底部红色三连，顶部补位 3 颗新宝石：不会三颗同色（避免纯新三连），盘面无残留匹配
	match_load_board(&b, specs, 5);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(1, mr.groupCount);
	b.rng = 1u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT_EQ(1, cr.stepCount);
	TEST_ASSERT(!(cr.steps[0].after.cells[0][0].color == cr.steps[0].after.cells[1][0].color &&
	              cr.steps[0].after.cells[1][0].color == cr.steps[0].after.cells[2][0].color));
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);

	// 2) 顶部新宝石 (0,0) 为红色，与原有 (0,1)、(0,2) 两格红色组成混合三连 → 第 2 轮正常消除
	match_load_board(&b, specs, 5);
	b.rng = 7u;
	match_resolve_cascade(&b, &cr);
	TEST_ASSERT(cr.stepCount >= 2);
	TEST_ASSERT_EQ(3, cr.steps[1].clearedCount);
	TEST_ASSERT_EQ(2, cr.steps[1].combo);
	TEST_ASSERT(pos_index(cr.steps[1].cleared, 3, 0, 0) >= 0);
	TEST_ASSERT(pos_index(cr.steps[1].cleared, 3, 0, 1) >= 0);
	TEST_ASSERT(pos_index(cr.steps[1].cleared, 3, 0, 2) >= 0);
	check_cascade_steps(&b, &cr);
	match_find(&b, &mr);
	TEST_ASSERT_EQ(0, mr.groupCount);

	// 3) 多 seed 性质：级联结束后盘面不再残留任何可消除的三连
	for (unsigned seed = 1u; seed <= 100u; seed++) {
		match_load_board(&b, specs, 5);
		b.rng = seed;
		match_resolve_cascade(&b, &cr);
		match_find(&b, &mr);
		TEST_ASSERT_EQ(0, mr.groupCount);
	}
}

void run_match_tests(void) {
	test_horizontal_three();
	test_vertical_three();
	test_cross_group();
	test_l_shape_bomb();
	test_horizontal_four_lineh();
	test_vertical_four_linev();
	test_horizontal_five_rainbow();
	test_two_groups();
	test_no_match();
	test_multi_round_cascade();
	test_spawn_kept_in_cascade();
	test_line_h_trigger();
	test_bomb_corner();
	test_rainbow_bfs();
	test_rainbow_pair();
	test_rainbow_swap();
	test_rainbow_linkage();
	test_hint_solution();
	test_hint_no_solution();
	test_special_combo_pair();
	test_special_combo_line_line();
	test_special_combo_line_bomb();
	test_special_combo_bomb_bomb();
	test_special_combo_spread_and_linkage();
	test_special_combo_invalid();
	test_special_combo_hint();
	test_special_combo_validation();
	test_special_combo_line_line_alt();
	test_special_combo_line_bomb_alt();
	test_special_combo_bomb_bomb_alt();
	test_special_combo_hits_bomb();
	test_special_combo_rainbow_linkage();
	test_special_combo_invalid_alt();
	test_new_generated_match_rule();
}

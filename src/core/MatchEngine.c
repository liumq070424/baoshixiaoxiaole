#include "gem/MatchEngine.h"
#include <stddef.h>
#include <string.h>

//一段连续同色格
typedef struct {
	int dir;		//0 横，1 纵
	int r, c;		//段首坐标
	int len;		//段长（≥3）
	int color;		//GemColor
} Run;

//一轮消除过程中的临时标记
typedef struct {
	int keep[BOARD_ROWS][BOARD_COLS];	//生成特殊宝石的格，本轮保留
	int mark[BOARD_ROWS][BOARD_COLS];	//本轮要消除的格
	Pos queue[MAX_CELLS];				//待触发的特殊宝石
	int head, tail;
	const BoardState* before;			//本轮开始前的盘面
} ClearCtx;

//并查集找根（隔代压缩）
static int match_root(int parent[], int x) {
	while (parent[x] != x) {
		parent[x] = parent[parent[x]];
		x = parent[x];
	}
	return x;
}

//扫描全盘横竖≥3的同色连续段，返回段数
static int match_scan_runs(const BoardModel* b, Run runs[]) {
	int count = 0;

	//横向：先定段首，再往右延伸
	for (int r = 0; r < BOARD_ROWS; r++) {
		int c = 0;
		while (c < BOARD_COLS) {
			int color = b->grid[r][c].color;
			if (color == GEM_EMPTY) {
				c++;
				continue;
			}
			int start = c;
			while (c + 1 < BOARD_COLS && b->grid[r][c + 1].color == color) {
				c++;
			}
			int len = c - start + 1;
			if (len >= 3) {
				runs[count].dir = 0;
				runs[count].r = r;
				runs[count].c = start;
				runs[count].len = len;
				runs[count].color = color;
				count++;
			}
			c++;
		}
	}

	//纵向：按列往下延伸，写法同横向
	for (int c = 0; c < BOARD_COLS; c++) {
		int r = 0;
		while (r < BOARD_ROWS) {
			int color = b->grid[r][c].color;
			if (color == GEM_EMPTY) {
				r++;
				continue;
			}
			int start = r;
			while (r + 1 < BOARD_ROWS && b->grid[r + 1][c].color == color) {
				r++;
			}
			int len = r - start + 1;
			if (len >= 3) {
				runs[count].dir = 1;
				runs[count].r = start;
				runs[count].c = c;
				runs[count].len = len;
				runs[count].color = color;
				count++;
			}
			r++;
		}
	}
	return count;
}

//标记一个格待消除；带特殊宝石的格同时入队等扩散
static void match_mark_cell(ClearCtx* ctx, int r, int c) {
	if (!board_in_bounds(r, c)) {
		return;
	}
	if (ctx->keep[r][c] || ctx->mark[r][c]) {
		return;
	}
	ctx->mark[r][c] = 1;
	if (ctx->before->cells[r][c].special != SPECIAL_NONE) {
		ctx->queue[ctx->tail].r = r;
		ctx->queue[ctx->tail].c = c;
		ctx->tail++;
	}
}

//Rainbow：从起点做四邻接同色 BFS，把连通块全部标记
static void match_mark_rainbow(ClearCtx* ctx, Pos start) {
	int visited[BOARD_ROWS][BOARD_COLS] = { 0 };
	Pos queue[MAX_CELLS];
	int head = 0, tail = 0;
	int color = ctx->before->cells[start.r][start.c].color;
	static const int dr[4] = { -1, 1, 0, 0 };
	static const int dc[4] = { 0, 0, -1, 1 };

	queue[tail++] = start;
	visited[start.r][start.c] = 1;
	while (head < tail) {
		Pos p = queue[head++];
		match_mark_cell(ctx, p.r, p.c);
		if (color == GEM_EMPTY) {
			continue;
		}
		for (int k = 0; k < 4; k++) {
			int nr = p.r + dr[k];
			int nc = p.c + dc[k];
			if (!board_in_bounds(nr, nc) || visited[nr][nc]) {
				continue;
			}
			if (ctx->before->cells[nr][nc].color != color) {
				continue;
			}
			visited[nr][nc] = 1;
			Pos next;
			next.r = nr;
			next.c = nc;
			queue[tail++] = next;
		}
	}
}

//按特殊宝石类型扩散：整行、整列、3×3 或同色连通块
static void match_spread(ClearCtx* ctx, Pos p, Special sp) {
	switch (sp) {
	case SPECIAL_LINE_H:
		for (int c = 0; c < BOARD_COLS; c++) {
			match_mark_cell(ctx, p.r, c);
		}
		break;
	case SPECIAL_LINE_V:
		for (int r = 0; r < BOARD_ROWS; r++) {
			match_mark_cell(ctx, r, p.c);
		}
		break;
	case SPECIAL_BOMB:
		for (int dr = -1; dr <= 1; dr++) {
			for (int dc = -1; dc <= 1; dc++) {
				match_mark_cell(ctx, p.r + dr, p.c + dc);
			}
		}
		break;
	case SPECIAL_RAINBOW:
		match_mark_rainbow(ctx, p);
		break;
	default:
		break;
	}
}

//拓展功能：彩虹宝石与行/列/炸弹联动时，清除以彩虹宝石为中心的5×5范围
static void match_mark_5x5(ClearCtx* ctx, Pos p) {
	for (int dr = -2; dr <= 2; dr++) {
		for (int dc = -2; dc <= 2; dc++) {
			match_mark_cell(ctx, p.r + dr, p.c + dc);
		}
	}
}

//按BoardModel的LCG约定取下一个颜色（0..4），用于联动时把行/列/炸弹转成普通宝石
static uint32_t match_next_random_color(BoardModel* b) {
	b->rng = b->rng * 1664525u + 1013904223u;
	return (b->rng >> 16) % 5u;
}

//把本轮触发的行/列/炸弹宝石转为颜色随机的普通宝石并保留在棋盘上
static void match_convert_special(ClearCtx* ctx, BoardModel* b, Pos p) {
	ctx->mark[p.r][p.c] = 0;
	ctx->keep[p.r][p.c] = 1;
	b->grid[p.r][p.c].color = (uint8_t)match_next_random_color(b);
	b->grid[p.r][p.c].special = SPECIAL_NONE;
}

//行/列/炸弹宝石（不含彩虹）
static int match_is_line_or_bomb(Special sp) {
	return sp == SPECIAL_LINE_H || sp == SPECIAL_LINE_V || sp == SPECIAL_BOMB;
}

//用正常规则试跑一遍触发队列，判断本轮是否同时触发了彩虹与行/列/炸弹
static int match_round_has_linkage(const ClearCtx* ctx) {
	ClearCtx tmp = *ctx;
	int hasRainbow = 0;
	int hasLineOrBomb = 0;

	while (tmp.head < tmp.tail) {
		Pos p = tmp.queue[tmp.head++];
		Special sp = (Special)tmp.before->cells[p.r][p.c].special;
		if (sp == SPECIAL_RAINBOW) {
			hasRainbow = 1;
		}
		else if (sp == SPECIAL_LINE_H || sp == SPECIAL_LINE_V || sp == SPECIAL_BOMB) {
			hasLineOrBomb = 1;
		}
		if (hasRainbow && hasLineOrBomb) {
			return 1;
		}
		match_spread(&tmp, p, sp);
	}
	return hasRainbow && hasLineOrBomb;
}

//处理触发队列：同时触发彩虹与行/列/炸弹走联动，否则按普通规则扩散
static void match_process_queue(ClearCtx* ctx, BoardModel* b) {
	if (match_round_has_linkage(ctx)) {
		while (ctx->head < ctx->tail) {
			Pos p = ctx->queue[ctx->head++];
			Special sp = (Special)ctx->before->cells[p.r][p.c].special;
			if (sp == SPECIAL_RAINBOW) {
				match_mark_5x5(ctx, p);
			}
			else if (match_is_line_or_bomb(sp)) {
				match_convert_special(ctx, b, p);
			}
		}
	}
	else {
		while (ctx->head < ctx->tail) {
			Pos p = ctx->queue[ctx->head++];
			Special sp = (Special)ctx->before->cells[p.r][p.c].special;
			match_spread(ctx, p, sp);
		}
	}
}

//组合第1轮：先标参与组合的两格（不触发它们自身扩散），再按组合类型清范围
static void match_apply_combo(ClearCtx* ctx, Pos a, Pos b2, Special spA, Special spB) {
	int aBomb = (spA == SPECIAL_BOMB);
	int bBomb = (spB == SPECIAL_BOMB);
	int aLine = (spA == SPECIAL_LINE_H || spA == SPECIAL_LINE_V);
	int bLine = (spB == SPECIAL_LINE_H || spB == SPECIAL_LINE_V);

	//参与组合的两格先标掉，避免进触发队列
	ctx->mark[a.r][a.c] = 1;
	ctx->mark[b2.r][b2.c] = 1;

	if (aLine && bLine) {
		//线+线：a格整行 + b格整列
		for (int c = 0; c < BOARD_COLS; c++) {
			match_mark_cell(ctx, a.r, c);
		}
		for (int r = 0; r < BOARD_ROWS; r++) {
			match_mark_cell(ctx, r, b2.c);
		}
	}
	else if (aBomb && bBomb) {
		//炸弹+炸弹：以a格为中心清5×5
		for (int dr = -2; dr <= 2; dr++) {
			for (int dc = -2; dc <= 2; dc++) {
				match_mark_cell(ctx, a.r + dr, a.c + dc);
			}
		}
	}
	else {
		//线+炸弹：以炸弹所在格为中心清3行+3列
		Pos center = aBomb ? a : b2;
		for (int dr = -1; dr <= 1; dr++) {
			for (int c = 0; c < BOARD_COLS; c++) {
				match_mark_cell(ctx, center.r + dr, c);
			}
		}
		for (int dc = -1; dc <= 1; dc++) {
			for (int r = 0; r < BOARD_ROWS; r++) {
				match_mark_cell(ctx, r, center.c + dc);
			}
		}
	}
}

//本轮倍率：第1轮×1、第2轮×2、第3轮×3……第5轮起封顶×5（连击逐轮递增）
static int round_multiplier(int round) {
	if (round <= 0) {
		return 1;
	}
	return round > 5 ? 5 : round;
}

//单轮得分：消除格数×10×倍率 + 生成特殊宝石×50
static int round_score(int clearedCount, int round, int spawnCount) {
	return clearedCount * 10 * round_multiplier(round) + 50 * spawnCount;
}

void match_find(const BoardModel* b, MatchResult* out) {//扫全盘横竖≥3连，共享格合并成组，定特殊宝石
	if (!out) {
		return;
	}
	out->groupCount = 0;
	out->cellCount = 0;
	if (!b) {
		return;
	}

	Run runs[MAX_CELLS];
	int runCount = match_scan_runs(b, runs);
	if (runCount == 0) {
		return;
	}

	//并查集：一段里的所有格连到同一祖先
	int parent[MAX_CELLS];
	int active[MAX_CELLS] = { 0 };
	for (int i = 0; i < MAX_CELLS; i++) {
		parent[i] = i;
	}
	for (int i = 0; i < runCount; i++) {
		Run* run = &runs[i];
		int first = run->r * BOARD_COLS + run->c;
		for (int k = 0; k < run->len; k++) {
			int r = run->dir == 0 ? run->r : run->r + k;
			int c = run->dir == 0 ? run->c + k : run->c;
			int id = r * BOARD_COLS + c;
			active[id] = 1;
			int a = match_root(parent, first);
			int root = match_root(parent, id);
			if (a != root) {
				parent[root] = a;
			}
		}
	}

	//按(r,c)升序扫格子，先遇到的格就是该组最小格，所以组和组内格子都有序
	int groupRoots[MAX_GROUPS];
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			int id = r * BOARD_COLS + c;
			if (!active[id]) {
				continue;
			}
			int root = match_root(parent, id);
			int gi = -1;
			for (int g = 0; g < out->groupCount; g++) {
				if (groupRoots[g] == root) {
					gi = g;
					break;
				}
			}
			if (gi < 0) {
				gi = out->groupCount;
				out->groupCount++;
				groupRoots[gi] = root;
				MatchGroup* g = &out->groups[gi];
				g->color = (GemColor)b->grid[r][c].color;
				g->cellCount = 0;
				g->spawn = SPECIAL_NONE;
				g->spawnPos.r = -1;
				g->spawnPos.c = -1;
			}
			MatchGroup* g = &out->groups[gi];
			g->cells[g->cellCount].r = r;
			g->cells[g->cellCount].c = c;
			g->cellCount++;
			out->cells[out->cellCount].r = r;
			out->cells[out->cellCount].c = c;
			out->cellCount++;
		}
	}

	//统计每组有没有横段、竖段，以及各方向的最大段长
	int hasH[MAX_GROUPS] = { 0 };
	int hasV[MAX_GROUPS] = { 0 };
	int maxH[MAX_GROUPS] = { 0 };
	int maxV[MAX_GROUPS] = { 0 };
	for (int i = 0; i < runCount; i++) {
		Run* run = &runs[i];
		int root = match_root(parent, run->r * BOARD_COLS + run->c);
		for (int g = 0; g < out->groupCount; g++) {
			if (groupRoots[g] != root) {
				continue;
			}
			if (run->dir == 0) {
				hasH[g] = 1;
				if (run->len > maxH[g]) {
					maxH[g] = run->len;
				}
			}
			else {
				hasV[g] = 1;
				if (run->len > maxV[g]) {
					maxV[g] = run->len;
				}
			}
			break;
		}
	}

	//按优先级定特殊宝石：横竖交叉>五连>四连>没有
	for (int g = 0; g < out->groupCount; g++) {
		MatchGroup* group = &out->groups[g];
		Special sp = SPECIAL_NONE;
		if (hasH[g] && hasV[g]) {
			sp = SPECIAL_BOMB;
		}
		else if (maxH[g] >= 5 || maxV[g] >= 5) {
			sp = SPECIAL_RAINBOW;
		}
		else if (maxH[g] == 4) {
			sp = SPECIAL_LINE_H;
		}
		else if (maxV[g] == 4) {
			sp = SPECIAL_LINE_V;
		}
		group->spawn = sp;
		if (sp == SPECIAL_NONE) {
			group->spawnPos.r = -1;
			group->spawnPos.c = -1;
		}
		else {
			group->spawnPos = group->cells[group->cellCount / 2];
		}
	}
}

//下落补位前更新“新生成宝石”标记矩阵：空位上方补入的格子记为 1（新生成），原有宝石随下落迁移原标记
static void match_update_new_mask(const BoardModel* b, unsigned char isNew[BOARD_ROWS][BOARD_COLS]) {
	unsigned char next[BOARD_ROWS][BOARD_COLS];
	int c, r;
	for (c = 0; c < BOARD_COLS; c++) {
		unsigned char flags[BOARD_ROWS];
		int count = 0;
		int emptyCount;
		for (r = 0; r < BOARD_ROWS; r++) {
			if (b->grid[r][c].color != GEM_EMPTY) {
				flags[count++] = isNew[r][c];
			}
		}
		emptyCount = BOARD_ROWS - count;
		for (r = 0; r < emptyCount; r++) {
			next[r][c] = 1;	//顶部补位生成的新宝石
		}
		for (r = 0; r < count; r++) {
			next[emptyCount + r][c] = flags[r];
		}
	}
	memcpy(isNew, next, sizeof(next));
}

//过滤掉完全由本轮新生成宝石组成的匹配组；混有原有宝石的组保留（新宝石可与原有宝石相消）
static void match_filter_new_groups(MatchResult* mr, const unsigned char isNew[BOARD_ROWS][BOARD_COLS]) {
	int src, dst = 0;
	for (src = 0; src < mr->groupCount; src++) {
		MatchGroup* g = &mr->groups[src];
		int hasOld = 0;
		for (int i = 0; i < g->cellCount; i++) {
			Pos p = g->cells[i];
			if (!isNew[p.r][p.c]) {
				hasOld = 1;
				break;
			}
		}
		if (!hasOld) {
			continue;
		}
		if (dst != src) {
			mr->groups[dst] = mr->groups[src];
		}
		dst++;
	}
	mr->groupCount = dst;
}

//解析一轮：扫描→生成→清除→扩散→计分→下落；没有匹配返回0
static int match_resolve_round(BoardModel* b, CascadeResult* out, int round,
                               unsigned char isNew[BOARD_ROWS][BOARD_COLS]) {
	MatchResult mr;
	match_find(b, &mr);
	if (mr.groupCount > 0) {
		match_filter_new_groups(&mr, isNew);
	}
	if (mr.groupCount == 0) {
		return 0;
	}

	CascadeStep* step = &out->steps[out->stepCount];
	step->round = round;
	step->combo = round_multiplier(round);
	step->clearedCount = 0;
	step->spawnCount = 0;
	step->score = 0;
	step->before = board_snapshot(b);

	ClearCtx ctx;
	memset(&ctx, 0, sizeof(ctx));
	ctx.before = &step->before;

	//先给每组定特殊宝石，生成格保留，其余格标记消除
	for (int g = 0; g < mr.groupCount; g++) {
		MatchGroup* group = &mr.groups[g];
		if (group->spawn != SPECIAL_NONE) {
			step->spawns[step->spawnCount] = group->spawnPos;
			step->spawnCount++;
			ctx.keep[group->spawnPos.r][group->spawnPos.c] = 1;
			b->grid[group->spawnPos.r][group->spawnPos.c].color = (uint8_t)group->color;
			b->grid[group->spawnPos.r][group->spawnPos.c].special = (uint8_t)group->spawn;
		}
		for (int i = 0; i < group->cellCount; i++) {
			Pos p = group->cells[i];
			if (ctx.keep[p.r][p.c]) {
				continue;
			}
			match_mark_cell(&ctx, p.r, p.c);
		}
	}

	match_process_queue(&ctx, b);

	//按(r,c)升序收集本轮清除格并真正清空
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			if (!ctx.mark[r][c]) {
				continue;
			}
			Pos p;
			p.r = r;
			p.c = c;
			step->cleared[step->clearedCount] = p;
			step->clearedCount++;
			board_erase(b, p);
		}
	}

	step->score = round_score(step->clearedCount, round, step->spawnCount);
	match_update_new_mask(b, isNew);
	board_apply_gravity_and_refill(b);
	step->after = board_snapshot(b);

	out->stepCount++;
	out->totalScore += step->score;
	return 1;
}

void match_resolve_cascade(BoardModel* b, CascadeResult* out) {//多轮消除：扫描→生成→清除→扩散→计分→下落→再扫描
	if (!out) {
		return;
	}
	out->stepCount = 0;
	out->totalScore = 0;
	if (!b) {
		return;
	}

	{
		unsigned char isNew[BOARD_ROWS][BOARD_COLS];
		memset(isNew, 0, sizeof(isNew));
		for (int round = 1; round <= MAX_ROUNDS; round++) {
			if (!match_resolve_round(b, out, round, isNew)) {
				break;
			}
		}
	}
}

int match_is_rainbow_pair(const BoardModel* b, Pos a, Pos b2) {//两格均为彩虹宝石返回1；只读
	if (!b) {
		return 0;
	}
	if (!board_in_bounds(a.r, a.c) || !board_in_bounds(b2.r, b2.c)) {
		return 0;
	}
	return b->grid[a.r][a.c].special == SPECIAL_RAINBOW &&
	       b->grid[b2.r][b2.c].special == SPECIAL_RAINBOW;
}

void match_resolve_rainbow_swap(BoardModel* b, Pos a, Pos b2, CascadeResult* out) {//双彩虹交换：交换→清全屏→下落补充→后续普通级联
	if (!out) {
		return;
	}
	out->stepCount = 0;
	out->totalScore = 0;
	if (!b || !match_is_rainbow_pair(b, a, b2) || !board_are_adjacent(a, b2)) {
		return;
	}

	board_swap(b, a, b2);

	//第1轮：全屏64格全部清除
	CascadeStep* step = &out->steps[0];
	step->round = 1;
	step->combo = round_multiplier(1);
	step->before = board_snapshot(b);
	step->clearedCount = 0;
	step->spawnCount = 0;
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			Pos p;
			p.r = r;
			p.c = c;
			step->cleared[step->clearedCount] = p;
			step->clearedCount++;
			board_erase(b, p);
		}
	}
	step->score = round_score(step->clearedCount, 1, step->spawnCount);
	{
		unsigned char isNew[BOARD_ROWS][BOARD_COLS];
		memset(isNew, 1, sizeof(isNew));	//全盘清空后补位的 64 格全部为新生成宝石
		board_apply_gravity_and_refill(b);
		step->after = board_snapshot(b);
		out->stepCount = 1;
		out->totalScore = step->score;

		//后续普通级联从第2轮继续（新生成宝石之间不能直接相消）
		for (int round = 2; round <= MAX_ROUNDS && out->stepCount < MAX_ROUNDS; round++) {
			if (!match_resolve_round(b, out, round, isNew)) {
				break;
			}
		}
	}
}

int match_is_special_combo(const BoardModel* b, Pos a, Pos b2) {//相邻的两颗行/列/炸弹宝石返回1；只读
	if (!b) {
		return 0;
	}
	if (!board_in_bounds(a.r, a.c) || !board_in_bounds(b2.r, b2.c)) {
		return 0;
	}
	if (!board_are_adjacent(a, b2)) {
		return 0;
	}
	return match_is_line_or_bomb((Special)b->grid[a.r][a.c].special) &&
	       match_is_line_or_bomb((Special)b->grid[b2.r][b2.c].special);
}

void match_resolve_special_combo(BoardModel* b, Pos a, Pos b2, CascadeResult* out) {//特殊宝石组合：交换→清第1轮→下落补充→第2轮起普通级联
	if (!out) {
		return;
	}
	out->stepCount = 0;
	out->totalScore = 0;
	if (!b || !match_is_special_combo(b, a, b2)) {
		return;
	}

	board_swap(b, a, b2);

	CascadeStep* step = &out->steps[0];
	step->round = 1;
	step->combo = round_multiplier(1);
	step->clearedCount = 0;
	step->spawnCount = 0;
	step->before = board_snapshot(b);

	ClearCtx ctx;
	memset(&ctx, 0, sizeof(ctx));
	ctx.before = &step->before;

	Special spA = (Special)ctx.before->cells[a.r][a.c].special;
	Special spB = (Special)ctx.before->cells[b2.r][b2.c].special;
	match_apply_combo(&ctx, a, b2, spA, spB);
	match_process_queue(&ctx, b);

	//按(r,c)升序收集第1轮清除格并真正清空
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			if (!ctx.mark[r][c]) {
				continue;
			}
			Pos p;
			p.r = r;
			p.c = c;
			step->cleared[step->clearedCount] = p;
			step->clearedCount++;
			board_erase(b, p);
		}
	}

	step->score = round_score(step->clearedCount, 1, step->spawnCount);
	{
		unsigned char isNew[BOARD_ROWS][BOARD_COLS];
		memset(isNew, 0, sizeof(isNew));
		match_update_new_mask(b, isNew);
		board_apply_gravity_and_refill(b);
		step->after = board_snapshot(b);
		out->stepCount = 1;
		out->totalScore = step->score;

		//第2轮起按普通级联继续
		for (int round = 2; round <= MAX_ROUNDS && out->stepCount < MAX_ROUNDS; round++) {
			if (!match_resolve_round(b, out, round, isNew)) {
				break;
			}
		}
	}
}

int match_find_hint(const BoardModel* b, Pos* outA, Pos* outB) {//逐格试右边、下边的交换，交换后能成连就返回
	if (!b || !outA || !outB) {
		return 0;
	}
	BoardModel copy = *b;//在副本上试，不动原棋盘，也不动rng
	for (int r = 0; r < BOARD_ROWS; r++) {
		for (int c = 0; c < BOARD_COLS; c++) {
			Pos a;
			a.r = r;
			a.c = c;
			for (int dir = 0; dir < 2; dir++) {
				Pos other;
				other.r = r + (dir == 1 ? 1 : 0);
				other.c = c + (dir == 0 ? 1 : 0);
				if (!board_in_bounds(other.r, other.c)) {
					continue;
				}
				if (match_is_rainbow_pair(b, a, other)) {//双彩虹交换也是合法操作
					*outA = a;
					*outB = other;
					return 1;
				}
				if (match_is_special_combo(b, a, other)) {//两颗行/列/炸弹宝石交换也是组合操作
					*outA = a;
					*outB = other;
					return 1;
				}
				board_swap(&copy, a, other);
				MatchResult mr;
				match_find(&copy, &mr);
				board_swap(&copy, a, other);//换回来再试下一对
				if (mr.groupCount > 0) {
					*outA = a;
					*outB = other;
					return 1;
				}
			}
		}
	}
	return 0;
}

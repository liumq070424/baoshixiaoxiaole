/* src/core/MatchEngine.c
 * 【本地临时桩实现】仅用于成员C在本地联调界面；
 * 正式实现由组长交付，拿到组长代码后请整体替换本文件。
 */
#include "gem/MatchEngine.h"

#include <string.h>

static int pos_equal(Pos a, Pos b)
{
    return a.r == b.r && a.c == b.c;
}

static int pos_less(Pos a, Pos b)
{
    if (a.r != b.r) return a.r < b.r;
    return a.c < b.c;
}

/* ---------------- match_find ---------------- */

typedef struct {
    Pos cells[BOARD_COLS];
    int len;
    int color;
    int horiz;  /* 1 = 横向，0 = 纵向 */
} Run;

typedef struct {
    int parent[64];
} UF;

static int uf_find(UF* uf, int x)
{
    while (uf->parent[x] != x) {
        uf->parent[x] = uf->parent[uf->parent[x]];
        x = uf->parent[x];
    }
    return x;
}

static void uf_union(UF* uf, int a, int b)
{
    int ra = uf_find(uf, a);
    int rb = uf_find(uf, b);
    if (ra != rb) uf->parent[rb] = ra;
}

void match_find(const BoardModel* b, MatchResult* out)
{
    Run runs[64];
    int runCount = 0;
    int r, c, i, j;
    UF uf;
    int groupOf[64];
    int groupCount = 0;
    uint8_t used[BOARD_ROWS][BOARD_COLS];

    memset(out, 0, sizeof(*out));
    if (!b) return;

    /* 横向 >=3 连 */
    for (r = 0; r < BOARD_ROWS; r++) {
        c = 0;
        while (c < BOARD_COLS) {
            int start = c;
            int color = b->grid[r][c].color;
            if (color == GEM_EMPTY) { c++; continue; }
            while (c + 1 < BOARD_COLS && b->grid[r][c + 1].color == color) c++;
            if (c - start + 1 >= 3 && runCount < 64) {
                Run* run = &runs[runCount];
                int k;
                run->color = color;
                run->len = c - start + 1;
                run->horiz = 1;
                for (k = 0; k < run->len; k++) {
                    run->cells[k].r = r;
                    run->cells[k].c = start + k;
                }
                runCount++;
            }
            c++;
        }
    }

    /* 纵向 >=3 连 */
    for (c = 0; c < BOARD_COLS; c++) {
        r = 0;
        while (r < BOARD_ROWS) {
            int start = r;
            int color = b->grid[r][c].color;
            if (color == GEM_EMPTY) { r++; continue; }
            while (r + 1 < BOARD_ROWS && b->grid[r + 1][c].color == color) r++;
            if (r - start + 1 >= 3 && runCount < 64) {
                Run* run = &runs[runCount];
                int k;
                run->color = color;
                run->len = r - start + 1;
                run->horiz = 0;
                for (k = 0; k < run->len; k++) {
                    run->cells[k].r = start + k;
                    run->cells[k].c = c;
                }
                runCount++;
            }
            r++;
        }
    }

    if (runCount == 0) return;

    /* 共享格的同色 run 合并成组 */
    for (i = 0; i < runCount; i++) uf.parent[i] = i;
    for (i = 0; i < runCount; i++) {
        for (j = i + 1; j < runCount; j++) {
            int a, k, share = 0;
            if (runs[i].color != runs[j].color) continue;
            for (a = 0; a < runs[i].len && !share; a++) {
                for (k = 0; k < runs[j].len; k++) {
                    if (pos_equal(runs[i].cells[a], runs[j].cells[k])) { share = 1; break; }
                }
            }
            if (share) uf_union(&uf, i, j);
        }
    }

    for (i = 0; i < 64; i++) groupOf[i] = -1;

    for (i = 0; i < runCount; i++) {
        int root = uf_find(&uf, i);
        MatchGroup* grp;
        int hasH = 0, hasV = 0, maxH = 0, maxV = 0;

        if (groupOf[root] < 0) {
            if (groupCount >= MAX_GROUPS) continue;
            groupOf[root] = groupCount;
            grp = &out->groups[groupCount];
            memset(grp, 0, sizeof(*grp));
            grp->color = (GemColor)runs[root].color;
            /* 收集该组所有 run 的格子（去重） */
            for (j = 0; j < runCount; j++) {
                int k;
                const Run* run;
                if (uf_find(&uf, j) != root) continue;
                run = &runs[j];
                if (run->horiz) { hasH = 1; if (run->len > maxH) maxH = run->len; }
                else { hasV = 1; if (run->len > maxV) maxV = run->len; }
                for (k = 0; k < run->len; k++) {
                    int dup = 0, m;
                    for (m = 0; m < grp->cellCount; m++) {
                        if (pos_equal(grp->cells[m], run->cells[k])) { dup = 1; break; }
                    }
                    if (!dup && grp->cellCount < MAX_CELLS)
                        grp->cells[grp->cellCount++] = run->cells[k];
                }
            }
            /* 按 (r, c) 升序排序 */
            for (j = 1; j < grp->cellCount; j++) {
                Pos key = grp->cells[j];
                int m = j - 1;
                while (m >= 0 && pos_less(key, grp->cells[m])) {
                    grp->cells[m + 1] = grp->cells[m];
                    m--;
                }
                grp->cells[m + 1] = key;
            }
            /* 判定特殊宝石（A-L3 优先级：交叉 Bomb > 5 连 Rainbow > 4 连 Line） */
            if (hasH && hasV) grp->spawn = SPECIAL_BOMB;
            else if (maxH >= 5 || maxV >= 5) grp->spawn = SPECIAL_RAINBOW;
            else if (maxH == 4) grp->spawn = SPECIAL_LINE_H;
            else if (maxV == 4) grp->spawn = SPECIAL_LINE_V;
            else grp->spawn = SPECIAL_NONE;
            if (grp->spawn != SPECIAL_NONE) grp->spawnPos = grp->cells[grp->cellCount / 2];
            else { grp->spawnPos.r = -1; grp->spawnPos.c = -1; }
            groupCount++;
        }
    }
    /* 组按组内最小格 (r, c) 升序排列，保证结果稳定（A-L2） */
    for (i = 1; i < groupCount; i++) {
        MatchGroup key = out->groups[i];
        int m = i - 1;
        while (m >= 0 && pos_less(key.cells[0], out->groups[m].cells[0])) {
            out->groups[m + 1] = out->groups[m];
            m--;
        }
        out->groups[m + 1] = key;
    }
    out->groupCount = groupCount;

    /* 所有组的并集，去重 */
    memset(used, 0, sizeof(used));
    for (i = 0; i < groupCount; i++) {
        int k;
        for (k = 0; k < out->groups[i].cellCount; k++) {
            Pos p = out->groups[i].cells[k];
            used[p.r][p.c] = 1;
        }
    }
    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            if (used[r][c] && out->cellCount < MAX_CELLS) {
                out->cells[out->cellCount].r = r;
                out->cells[out->cellCount].c = c;
                out->cellCount++;
            }
        }
    }
}

/* ---------------- match_resolve_cascade ---------------- */

typedef struct {
    const BoardState* before;
    uint8_t clearFlag[BOARD_ROWS][BOARD_COLS];
    uint8_t protect[BOARD_ROWS][BOARD_COLS];
    uint8_t triggered[BOARD_ROWS][BOARD_COLS];
    Pos queue[MAX_CELLS * 2];
    int qh, qt;
    CascadeStep* step;
} CascadeCtx;

static void ctx_add_clear(CascadeCtx* cx, int r, int c)
{
    Gem g;
    if (!board_in_bounds(r, c)) return;
    if (cx->protect[r][c] || cx->clearFlag[r][c]) return;
    g = cx->before->cells[r][c];
    if (g.color == GEM_EMPTY) return;
    cx->clearFlag[r][c] = 1;
    if (cx->step->clearedCount < MAX_CELLS) {
        Pos p;
        p.r = r;
        p.c = c;
        cx->step->cleared[cx->step->clearedCount++] = p;
    }
    if (g.special != SPECIAL_NONE && !cx->triggered[r][c]) {
        Pos p;
        cx->triggered[r][c] = 1;
        p.r = r;
        p.c = c;
        if (cx->qt < (int)(sizeof(cx->queue) / sizeof(cx->queue[0])))
            cx->queue[cx->qt++] = p;
    }
}

static void ctx_expand(CascadeCtx* cx, Pos p)
{
    Gem g = cx->before->cells[p.r][p.c];
    int i;
    if (g.special == SPECIAL_LINE_H) {
        for (i = 0; i < BOARD_COLS; i++) ctx_add_clear(cx, p.r, i);
    } else if (g.special == SPECIAL_LINE_V) {
        for (i = 0; i < BOARD_ROWS; i++) ctx_add_clear(cx, i, p.c);
    } else if (g.special == SPECIAL_BOMB) {
        int dr, dc;
        for (dr = -1; dr <= 1; dr++)
            for (dc = -1; dc <= 1; dc++)
                ctx_add_clear(cx, p.r + dr, p.c + dc);
    } else if (g.special == SPECIAL_RAINBOW) {
        uint8_t vis[BOARD_ROWS][BOARD_COLS];
        Pos q[MAX_CELLS];
        int h = 0, t = 0;
        int color = g.color;
        static const int dr[4] = { -1, 1, 0, 0 };
        static const int dc[4] = { 0, 0, -1, 1 };
        memset(vis, 0, sizeof(vis));
        vis[p.r][p.c] = 1;
        q[t++] = p;
        while (h < t) {
            Pos cur = q[h++];
            int d;
            ctx_add_clear(cx, cur.r, cur.c);
            for (d = 0; d < 4; d++) {
                int nr = cur.r + dr[d];
                int nc = cur.c + dc[d];
                if (!board_in_bounds(nr, nc) || vis[nr][nc]) continue;
                if (cx->before->cells[nr][nc].color != color) continue;
                vis[nr][nc] = 1;
                if (t < MAX_CELLS) q[t++] = (Pos){ nr, nc };
            }
        }
    }
}

void match_resolve_cascade(BoardModel* b, CascadeResult* out)
{
    int round;
    out->stepCount = 0;
    out->totalScore = 0;
    if (!b) return;

    for (round = 1; round <= MAX_ROUNDS; round++) {
        MatchResult mr;
        CascadeStep* step = &out->steps[out->stepCount];
        CascadeCtx cx;
        Gem spawnGems[BOARD_ROWS][BOARD_COLS];
        int gi, i;

        match_find(b, &mr);
        if (mr.groupCount == 0) break;

        memset(step, 0, sizeof(*step));
        memset(&cx, 0, sizeof(cx));
        memset(spawnGems, 0, sizeof(spawnGems));
        step->round = round;
        step->before = board_snapshot(b);
        cx.before = &step->before;
        cx.step = step;

        /* 1. 选定生成位置（保护不被清除），记录生成的特殊宝石 */
        for (gi = 0; gi < mr.groupCount; gi++) {
            const MatchGroup* grp = &mr.groups[gi];
            if (grp->spawn != SPECIAL_NONE && board_in_bounds(grp->spawnPos.r, grp->spawnPos.c)) {
                Pos sp = grp->spawnPos;
                Gem sg;
                cx.protect[sp.r][sp.c] = 1;
                if (step->spawnCount < MAX_CELLS) step->spawns[step->spawnCount++] = sp;
                sg.color = (uint8_t)grp->color;
                sg.special = (uint8_t)grp->spawn;
                spawnGems[sp.r][sp.c] = sg;
            }
        }

        /* 2. 初始清除集：各组所有格（生成格除外） */
        for (gi = 0; gi < mr.groupCount; gi++) {
            const MatchGroup* grp = &mr.groups[gi];
            for (i = 0; i < grp->cellCount; i++) {
                ctx_add_clear(&cx, grp->cells[i].r, grp->cells[i].c);
            }
        }

        /* 3. 特殊宝石扩散（队列） */
        while (cx.qh < cx.qt) {
            Pos p = cx.queue[cx.qh++];
            ctx_expand(&cx, p);
        }

        /* 4. 应用：放置特殊宝石 → 清除 → 计分 → 下落补充 */
        for (gi = 0; gi < step->spawnCount; gi++) {
            Pos sp = step->spawns[gi];
            b->grid[sp.r][sp.c] = spawnGems[sp.r][sp.c];
        }
        for (i = 0; i < step->clearedCount; i++) {
            board_erase(b, step->cleared[i]);
        }

        step->combo = round < 5 ? round : 5;
        step->score = step->clearedCount * 10 * step->combo + step->spawnCount * 50;

        board_apply_gravity_and_refill(b);
        step->after = board_snapshot(b);

        out->totalScore += step->score;
        out->stepCount++;
    }
}

/* ---------------- match_find_hint ---------------- */

int match_find_hint(const BoardModel* b, Pos* outA, Pos* outB)
{
    BoardModel tmp;
    int r, c;
    if (!b) return 0;
    tmp = *b;

    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            Pos a = { r, c };
            Pos nbrs[2];
            int n = 0, k;
            if (c + 1 < BOARD_COLS) nbrs[n++] = (Pos){ r, c + 1 };
            if (r + 1 < BOARD_ROWS) nbrs[n++] = (Pos){ r + 1, c };
            for (k = 0; k < n; k++) {
                MatchResult mr;
                Pos p = nbrs[k];
                if (tmp.grid[a.r][a.c].color == GEM_EMPTY || tmp.grid[p.r][p.c].color == GEM_EMPTY)
                    continue;
                board_swap(&tmp, a, p);
                match_find(&tmp, &mr);
                if (mr.groupCount > 0) {
                    if (outA) *outA = a;
                    if (outB) *outB = p;
                    return 1;
                }
                board_swap(&tmp, a, p);
            }
        }
    }
    return 0;
}

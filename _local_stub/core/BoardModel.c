/* src/core/BoardModel.c
 * 【本地临时桩实现】仅用于成员C在本地联调界面；
 * 正式实现由成员B交付，拿到组长仓库骨架/成员B代码后请整体替换本文件。
 */
#include "gem/BoardModel.h"

#include <stdio.h>
#include <string.h>

/* 全组统一随机数约定（任务拆分 A-B3）：线性同余 + 取高位 */
static uint32_t rng_next(BoardModel* b)
{
    b->rng = b->rng * 1664525u + 1013904223u;
    return b->rng;
}

static Gem make_gem(int color)
{
    Gem g;
    g.color = (uint8_t)color;
    g.special = SPECIAL_NONE;
    return g;
}

void board_init(BoardModel* b, uint32_t seed)
{
    int r, c;
    if (!b) return;
    b->rng = (seed == 0) ? 1u : seed;

    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            int color;
            for (;;) {
                color = (int)((rng_next(b) >> 16) % 5u);
                if (c >= 2 && b->grid[r][c - 1].color == color && b->grid[r][c - 2].color == color)
                    continue;
                if (r >= 2 && b->grid[r - 1][c].color == color && b->grid[r - 2][c].color == color)
                    continue;
                break;
            }
            b->grid[r][c] = make_gem(color);
        }
    }
}

int board_in_bounds(int r, int c)
{
    return r >= 0 && r < BOARD_ROWS && c >= 0 && c < BOARD_COLS;
}

const Gem* board_at(const BoardModel* b, int r, int c)
{
    if (!b || !board_in_bounds(r, c)) return NULL;
    return &b->grid[r][c];
}

void board_set(BoardModel* b, Pos p, Gem g)
{
    if (!b || !board_in_bounds(p.r, p.c)) return;
    b->grid[p.r][p.c] = g;
}

int board_are_adjacent(Pos a, Pos b)
{
    int dr = a.r - b.r;
    int dc = a.c - b.c;
    if (dr < 0) dr = -dr;
    if (dc < 0) dc = -dc;
    return dr + dc == 1;
}

void board_swap(BoardModel* b, Pos a, Pos bpos)
{
    Gem tmp;
    if (!b || !board_in_bounds(a.r, a.c) || !board_in_bounds(bpos.r, bpos.c)) return;
    tmp = b->grid[a.r][a.c];
    b->grid[a.r][a.c] = b->grid[bpos.r][bpos.c];
    b->grid[bpos.r][bpos.c] = tmp;
}

void board_erase(BoardModel* b, Pos p)
{
    Gem empty;
    if (!b || !board_in_bounds(p.r, p.c)) return;
    empty.color = GEM_EMPTY;
    empty.special = SPECIAL_NONE;
    b->grid[p.r][p.c] = empty;
}

void board_apply_gravity_and_refill(BoardModel* b)
{
    int c, r;
    if (!b) return;
    for (c = 0; c < BOARD_COLS; c++) {
        int write = BOARD_ROWS - 1;
        for (r = BOARD_ROWS - 1; r >= 0; r--) {
            if (b->grid[r][c].color != GEM_EMPTY) {
                if (write != r) b->grid[write][c] = b->grid[r][c];
                write--;
            }
        }
        for (r = write; r >= 0; r--) {
            b->grid[r][c] = make_gem((int)((rng_next(b) >> 16) % 5u));
        }
    }
}

BoardState board_snapshot(const BoardModel* b)
{
    BoardState s;
    memset(&s, 0, sizeof(s));
    if (b) memcpy(s.cells, b->grid, sizeof(s.cells));
    return s;
}

void board_restore(BoardModel* b, BoardState s)
{
    if (!b) return;
    memcpy(b->grid, s.cells, sizeof(s.cells));
}

void board_dump(const BoardModel* b, char* out, int outSize)
{
    int r, c, pos = 0;
    if (!b || !out || outSize <= 0) return;
    out[0] = '\0';
    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            int n = snprintf(out + pos, (size_t)(outSize - pos), "%s%X%X",
                             c ? " " : "",
                             (unsigned)b->grid[r][c].color,
                             (unsigned)b->grid[r][c].special);
            if (n < 0 || pos + n >= outSize) {
                out[outSize - 1] = '\0';
                return;
            }
            pos += n;
        }
        if (pos + 1 < outSize) {
            out[pos++] = '\n';
            out[pos] = '\0';
        }
    }
}

/* 严格格式（任务拆分 A-B5）：8 行，每行 8 个两位 token，token 间一个空格，行末无多余空格 */
int board_load_dump(BoardModel* b, const char* text)
{
    Gem tmp[BOARD_ROWS][BOARD_COLS];
    const char* p = text;
    int r, c;
    if (!b || !text) return 0;

    for (r = 0; r < BOARD_ROWS; r++) {
        for (c = 0; c < BOARD_COLS; c++) {
            int color, special;
            if (p[0] < '0' || p[0] > '5') return 0;
            if (p[1] < '0' || p[1] > '4') return 0;
            color = p[0] - '0';
            special = p[1] - '0';
            p += 2;
            tmp[r][c].color = (uint8_t)color;
            tmp[r][c].special = (uint8_t)special;
            if (c < BOARD_COLS - 1) {
                if (*p != ' ') return 0;
                p++;
            }
        }
        if (*p == '\r' && p[1] == '\n') p += 2;
        else if (*p == '\n') p++;
        else if (r < BOARD_ROWS - 1 || *p != '\0') return 0;
    }
    if (*p != '\0') return 0;

    memcpy(b->grid, tmp, sizeof(tmp));
    return 1;
}

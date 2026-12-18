#include <stdio.h>
#include "GameView.h"
static int fails = 0;
static void chk(int x, int y, int bx, int by, int cs, int er, int ec) {
    Pos p = view_pixel_to_cell(x, y, bx, by, cs);
    if (p.r != er || p.c != ec) {
        printf("FAIL (%d,%d) bx=%d by=%d cs=%d -> (%d,%d) expected (%d,%d)\n", x, y, bx, by, cs, p.r, p.c, er, ec);
        fails++;
    }
}
int main(void) {
    int cs = 64, bx = 24, by = 110;
    chk(bx, by, bx, by, cs, 0, 0);                       /* 左上角边界算该格 */
    chk(bx + cs - 1, by + cs - 1, bx, by, cs, 0, 0);     /* 第 0 格右下像素仍在 0 格 */
    chk(bx + 7 * cs, by + 7 * cs, bx, by, cs, 7, 7);     /* 右下角格左上 */
    chk(bx + 8 * cs - 1, by + 8 * cs - 1, bx, by, cs, 7, 7);
    chk(bx + 8 * cs, by, bx, by, cs, -1, -1);            /* 右边界外 */
    chk(bx, by + 8 * cs, bx, by, cs, -1, -1);            /* 下边界外 */
    chk(bx - 1, by, bx, by, cs, -1, -1);                 /* 左上方向外 */
    chk(bx, by - 1, bx, by, cs, -1, -1);
    chk(bx + 3 * cs, by + 5 * cs, bx, by, cs, 5, 3);     /* 任意格 */
    chk(10, 20, 10, 20, 32, 0, 0);                       /* cellSize 变化 */
    chk(10 + 4 * 32 + 31, 20 + 2 * 32 + 31, 10, 20, 32, 2, 4);
    chk(10 + 8 * 32, 20 + 8 * 32 - 1, 10, 20, 32, -1, -1);
    chk(0, 0, 0, 0, 1, 0, 0);
    chk(7, 7, 0, 0, 1, 7, 7);
    chk(8, 7, 0, 0, 1, -1, -1);
    chk(0, 0, 0, 0, 0, -1, -1);                          /* 非法 cellSize */
    chk(-5, -5, 0, 0, 64, -1, -1);
    printf(fails ? "PIXEL TEST FAILED (%d)\n" : "PIXEL TEST OK\n", fails);
    return fails ? 1 : 0;
}

#include <stddef.h>
#include "gem/BoardModel.h"

/*B1.1判断给定坐标 (r, c) 是否落在 8×8 棋盘范围内*/
int board_in_bounds(int r, int c) {
    return r >= 0 && r < BOARD_ROWS && c >= 0 && c < BOARD_COLS;
}

/*B1.2按坐标取得指向棋盘单格的指针，供调用方读取该格的颜色和特殊类型*/
const Gem* board_at(const BoardModel* b, int r, int c) {
    if (!board_in_bounds(r, c)) {
        return NULL;
    }
    return &b->grid[r][c];
}

/*B1.3把一个 Gem 整体写入指定格子，用于测试摆盘、生成特殊宝石等场景*/
void board_set(BoardModel* b, Pos p, Gem g){
    if(board_in_bounds(p.r, p.c) == 0){
        return;
    }else{
        b->grid[p.r][p.c] = g;
    }
}

/*B1.4判断两格是否上下左右相邻（四邻接），供点选交换、特殊宝石 BFS 等使用*/
static int jueduizhi(int a, int b){
    if(a > b)
    {
        return a - b;
    }else{
        return b - a;
    }
}
int board_are_adjacent(Pos a, Pos b){
    if(board_in_bounds(a.r, a.c) == 0 || board_in_bounds(b.r, b.c) == 0){
        return 0;
    }
    if(jueduizhi(a.r, b.r) + jueduizhi(a.c, b.c) == 1){
        return 1;
    }
    return 0;
}

/*B1.5无条件交换棋盘上两格的宝石内容；不判断两格是否相邻、不判断交换后是否合法*/
void board_swap(BoardModel* board, Pos a, Pos b){
    if(board_in_bounds(a.r, a.c) == 0 || board_in_bounds(b.r, b.c) == 0){
        return;
    }

    Gem s = board->grid[a.r][a.c];
    board->grid[a.r][a.c] = board->grid[b.r][b.c];
    board->grid[b.r][b.c] = s;
}

/*B1.6把指定格子清空，表示该格被消除，后续由下落补充逻辑处理*/
void board_erase(BoardModel* b, Pos p){
    if(board_in_bounds(p.r, p.c) == 0){
        return;
    }
    b->grid[p.r][p.c].color = GEM_EMPTY;
    b->grid[p.r][p.c].special = SPECIAL_NONE;
}

/*B2.1把棋盘当前全部 64 格的宝石内容复制成一个 BoardState 快照，以值类型返回*/
BoardState board_snapshot(const BoardModel* b){
    BoardState s;
    for(int i = 0; i < BOARD_ROWS; i++){
        for(int j = 0; j < BOARD_COLS; j++){
            s.cells[i][j] = b->grid[i][j];
        }
    }
    return s;
}

/*B2.2把一份 BoardState 快照写回棋盘，把棋盘内容还原到快照时的状态*/
void board_restore(BoardModel* b, BoardState s){
    for(int i = 0; i < BOARD_ROWS; i++){
        for(int j = 0; j < BOARD_COLS; j++){
            b->grid[i][j] = s.cells[i][j];
        }
    }
}

/*B3用给定种子初始化棋盘的随机数状态，并按行优先顺序逐格生成一个 8×8、没有初始三连的随机盘面*/
//随机数生成器
static uint32_t board_next_random(BoardModel* b)
{
    b->rng = b->rng * 1664525u + 1013904223u;
    return b->rng;
}
//随机取一个颜色
static uint32_t board_next_color(BoardModel* b)
{
    uint32_t value;

    value = board_next_random(b);

    /* 除以 65536 就是取高16位对应的整数部分，再对5取模得到 0..4 */
    return (value / 65536u) % 5u;
}
void board_init(BoardModel* b, uint32_t seed)
{
    int r;
    int c;
    uint32_t color;

    // 1. 初始化随机数状态，seed 为 0 时按 1 处理
    if(seed == 0u){
        b->rng = 1u;
    }else{
        b->rng = seed;
    }

    //2. 行优先逐格填
    for (r = 0; r < BOARD_ROWS; ++r) 
    {
        for (c = 0; c < BOARD_COLS; ++c) 
        {
            //3. 反复取色，直到不会形成三连
            while (1)
            {
                color = board_next_color(b);

                //横向检查：只有 c >= 2 才能访问左边两格
                if (c >= 2 &&
                    b->grid[r][c - 1].color == (uint8_t)color &&
                    b->grid[r][c - 2].color == (uint8_t)color) 
                {
                    continue;  /* 会横向三连，丢弃重取 */
                }

                //纵向检查：只有 r >= 2 才能访问上边两格
                if (r >= 2 &&
                    b->grid[r - 1][c].color == (uint8_t)color &&
                    b->grid[r - 2][c].color == (uint8_t)color) {
                    continue;  /* 会纵向三连，丢弃重取 */
                }

                //合法颜色
                break;
            }

            //4. 写入格子
            b->grid[r][c].color = (uint8_t)color;
            b->grid[r][c].special = SPECIAL_NONE;
        }
    }
}
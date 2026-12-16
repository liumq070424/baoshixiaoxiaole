#include <stddef.h>
#include "gem/BoardModel.h"

//判断给定坐标 (r, c) 是否落在 8×8 棋盘范围内
int board_in_bounds(int r, int c) {
    return r >= 0 && r < BOARD_ROWS && c >= 0 && c < BOARD_COLS;
}

//按坐标取得指向棋盘单格的指针，供调用方读取该格的颜色和特殊类型
const Gem* board_at(const BoardModel* b, int r, int c) {
    if (!board_in_bounds(r, c)) {
        return NULL;
    }
    return &b->grid[r][c];
}

//把一个 Gem 整体写入指定格子，用于测试摆盘、生成特殊宝石等场景
void board_set(BoardModel* b, Pos p, Gem g){
    if(board_in_bounds(p.r, p.c) == 0){
        return;
    }else{
        b->grid[p.r][p.c] = g;
    }
}

//判断两格是否上下左右相邻（四邻接），供点选交换、特殊宝石 BFS 等使用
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

//无条件交换棋盘上两格的宝石内容；不判断两格是否相邻、不判断交换后是否合法
void board_swap(BoardModel* board, Pos a, Pos b){
    if(board_in_bounds(a.r, a.c) == 0 || board_in_bounds(b.r, b.c) == 0){
        return;
    }

    Gem s = board->grid[a.r][a.c];
    board->grid[a.r][a.c] = board->grid[b.r][b.c];
    board->grid[b.r][b.c] = s;
}

//把指定格子清空，表示该格被消除，后续由下落补充逻辑处理
void board_erase(BoardModel* b, Pos p){
    if(board_in_bounds(p.r, p.c) == 0){
        return;
    }
    b->grid[p.r][p.c].color = GEM_EMPTY;
    b->grid[p.r][p.c].special = SPECIAL_NONE;
}

//把棋盘当前全部 64 格的宝石内容复制成一个 BoardState 快照，以值类型返回
BoardState board_snapshot(const BoardModel* b){
    BoardState s;
    for(int i = 0; i < BOARD_ROWS; i++){
        for(int j = 0; j < BOARD_COLS; j++){
            s.cells[i][j] = b->grid[i][j];
        }
    }
    return s;
}

//把一份 BoardState 快照写回棋盘，把棋盘内容还原到快照时的状态
void board_restore(BoardModel* b, BoardState s){
    for(int i = 0; i < BOARD_ROWS; i++){
        for(int j = 0; j < BOARD_COLS; j++){
            b->grid[i][j] = s.cells[i][j];
        }
    }
}

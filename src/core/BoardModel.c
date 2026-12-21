#include <stddef.h>
#include "gem/BoardModel.h"

/*A-B1.1:判断给定坐标 (r, c) 是否落在 8×8 棋盘范围内*/
int board_in_bounds(int r, int c) {
    return r >= 0 && r < BOARD_ROWS && c >= 0 && c < BOARD_COLS;
}

/*A-B1.2:按坐标取得指向棋盘单格的指针，供调用方读取该格的颜色和特殊类型*/
const Gem* board_at(const BoardModel* b, int r, int c) {
    if (!board_in_bounds(r, c)) {
        return NULL;
    }
    return &b->grid[r][c];
}

/*A-B1.3:把一个 Gem 整体写入指定格子，用于测试摆盘、生成特殊宝石等场景*/
void board_set(BoardModel* b, Pos p, Gem g){
    if(board_in_bounds(p.r, p.c) == 0){
        return;
    }else{
        b->grid[p.r][p.c] = g;
    }
}

/*A-B1.4:判断两格是否上下左右相邻（四邻接），供点选交换、特殊宝石 BFS 等使用*/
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

/*A-B1.5:无条件交换棋盘上两格的宝石内容；不判断两格是否相邻、不判断交换后是否合法*/
void board_swap(BoardModel* board, Pos a, Pos b){
    if(board_in_bounds(a.r, a.c) == 0 || board_in_bounds(b.r, b.c) == 0){
        return;
    }

    Gem s = board->grid[a.r][a.c];
    board->grid[a.r][a.c] = board->grid[b.r][b.c];
    board->grid[b.r][b.c] = s;
}

/*A-B1.6:把指定格子清空，表示该格被消除，后续由下落补充逻辑处理*/
void board_erase(BoardModel* b, Pos p){
    if(board_in_bounds(p.r, p.c) == 0){
        return;
    }
    b->grid[p.r][p.c].color = GEM_EMPTY;
    b->grid[p.r][p.c].special = SPECIAL_NONE;
}

/*A-B2.1:把棋盘当前全部 64 格的宝石内容复制成一个 BoardState 快照，以值类型返回*/
BoardState board_snapshot(const BoardModel* b){
    BoardState s;
    for(int i = 0; i < BOARD_ROWS; i++){
        for(int j = 0; j < BOARD_COLS; j++){
            s.cells[i][j] = b->grid[i][j];
        }
    }
    return s;
}

/*A-B2.2:把一份 BoardState 快照写回棋盘，把棋盘内容还原到快照时的状态*/
void board_restore(BoardModel* b, BoardState s){
    for(int i = 0; i < BOARD_ROWS; i++){
        for(int j = 0; j < BOARD_COLS; j++){
            b->grid[i][j] = s.cells[i][j];
        }
    }
}

/*A-B3:用给定种子初始化棋盘的随机数状态，并按行优先顺序逐格生成一个 8×8、没有初始三连的随机盘面*/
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
//A-B3主函数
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

/*A-B4:对棋盘每一列独立执行重力下落，并用 b->rng 在顶部空位补满新宝石，处理完后棋盘不再有 GEM_EMPTY*/
/* 规则补充（12-21）：本次补位新生成的宝石之间不能直接形成三连（新-新-新）；
   与盘面已有宝石可以形成三连（会在后续匹配阶段正常消除）。
   用局部二维标记数组 refilled 记录本次补位生成的格子，取色时若会与左侧两格或上方两格
   已经生成的新宝石构成三连则重取随机数（与 board_init 的防三连思路一致）。 */
//顺序表
typedef struct{
    Gem data[BOARD_ROWS];
    int length;
}SeqList;
//初始化
static void initList(SeqList *L)
{
    L->length = 0;
}
//尾插
static int appendElem(SeqList *L, Gem e)
{
    if(L->length >= BOARD_ROWS)
    {
        return 0;
    }
    L->data[L->length] = e;
    L->length++;
    return 1;
}
//A-B4主函数
void board_apply_gravity_and_refill(BoardModel* b)
{
    int emptyCount;
    int c, r, i;
    unsigned char refilled[BOARD_ROWS][BOARD_COLS];
    for(r = 0; r < BOARD_ROWS; r++)
    {
        for(c = 0; c < BOARD_COLS; c++)
        {
            refilled[r][c] = 0;
        }
    }
    //遍历每一列
    for(c = 0; c < BOARD_COLS; c++)
    {
        SeqList column;
        initList(&column);
        emptyCount = 0;
        //将当前列的非空宝石按原顺序收入顺序表，并统计空位数
        for(r = 0; r < BOARD_ROWS; r++)
        {
            if(b->grid[r][c].color == GEM_EMPTY)
            {
                emptyCount++;
                continue;
            }
            appendElem(&column, b->grid[r][c]);
        }
        //原有宝石按相对顺序落到列底部
        for(i = 0; i < column.length; i++)
        {
            b->grid[emptyCount + i][c] = column.data[i];
        }
        //顶部空位逐个生成新宝石：新生成宝石之间不能直接形成三连（与已有宝石可形成三连）
        //按原顺序表头插法等价顺序从补位块底部向上生成，使无冲突时随机颜色分布与原来一致
        for(r = emptyCount - 1; r >= 0; r--)
        {
            uint8_t color;
            while(1)
            {
                color = (uint8_t)board_next_color(b);
                //横向：左侧两格均为本次补位新宝石且同色时，会形成纯新三连，重取
                if(c >= 2 &&
                   refilled[r][c - 1] && refilled[r][c - 2] &&
                   b->grid[r][c - 1].color == color &&
                   b->grid[r][c - 2].color == color)
                {
                    continue;
                }
                //纵向：下方两格均为本次补位新宝石且同色时，会形成纯新三连，重取
                if(r + 2 < BOARD_ROWS &&
                   refilled[r + 1][c] && refilled[r + 2][c] &&
                   b->grid[r + 1][c].color == color &&
                   b->grid[r + 2][c].color == color)
                {
                    continue;
                }
                break;
            }
            b->grid[r][c].color = color;
            b->grid[r][c].special = SPECIAL_NONE;
            refilled[r][c] = 1;
        }
    }
}

/*A-B5.1:把盘面的 64 格导出为 8 行稳定文本*/
void board_dump(const BoardModel* b, char* out, int outSize)
{
    //边界检查
    if(out == NULL || outSize <= 0)
    {
        return;
    }

    for(int r = 0; r < BOARD_ROWS; r++)
    {
        for (int c = 0; c < BOARD_COLS; c++)
        {
            //生成token
            //先按 int 算再显式转回 char，避免 MSVC 报 C4244 截断警告
            char colorChar = (char)('0' + b->grid[r][c].color);
            char specialChar = (char)('0' + b->grid[r][c].special);

            // 将字符写入输出缓冲区
            int index = (r * (BOARD_COLS * 3)) + (c * 3);  //每个格子占3个字符
            if (index + 2 < outSize) {
                out[index] = colorChar;
                out[index + 1] = specialChar;

                if (c < BOARD_COLS - 1) {
                    out[index + 2] = ' ';   //分隔
                }else{
                    out[index + 2] = '\n';  //换行
                }
            }
        }
    }

    if(BOARD_ROWS * (BOARD_COLS * 3) < outSize) {
        out[BOARD_ROWS * (BOARD_COLS * 3)] = '\0';
    }else{
        out[outSize - 1] = '\0';
    }
}

/*A-B5.2:严格校验 8 行 × 8 token 的文本；全部合法时把 64 格写回 b->grid 并返回 1，否则返回 0 且保持棋盘不变*/
int board_load_dump(BoardModel* b, const char* text)
{
    if(text == NULL || text[0] == '\0')
    {
        return 0;
    }

    int index = 0;  //表示是棋盘中的第几个
    const char *p = text;
    Gem t[BOARD_ROWS][BOARD_COLS];  //临时棋盘
    for(index = 0; index < BOARD_ROWS * BOARD_COLS; index++)
    {

        //读取颜色和特殊类型字符
        char colorChar = p[index * 3];
        char specialChar = p[index * 3 + 1];

        //检查颜色和特殊类型是否合法
        if(colorChar < '0' || colorChar > '5' || specialChar < '0' || specialChar > '4')
        {
            return 0;
        }

        //将字符转换为整数并写入临时棋盘
        t[index / BOARD_COLS][index % BOARD_COLS].color = (uint8_t)(colorChar - '0');
        t[index / BOARD_COLS][index % BOARD_COLS].special = (uint8_t)(specialChar - '0');

        //检查分隔符或换行符
        if(index % BOARD_COLS < BOARD_COLS - 1)
        {
            if(p[index * 3 + 2] != ' ')
            {
                return 0;
            }
        }else if(index % BOARD_COLS == BOARD_COLS - 1){
            if(p[index * 3 + 2] != '\n')
            {
                return 0;
            }
        }
    }

    if(p[index * 3] != '\0')
    {
        return 0;
    }

    // 将临时棋盘的内容复制到实际棋盘
    for(int r = 0; r < BOARD_ROWS; r++)
    {
        for(int c = 0; c < BOARD_COLS; c++)
        {
            b->grid[r][c] = t[r][c];
        }
    }

    return 1;
}

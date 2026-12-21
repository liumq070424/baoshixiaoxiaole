#ifndef GEM_TYPES_H
#define GEM_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

//棋盘尺寸与匹配容量上限
enum {
    BOARD_ROWS = 8,
    BOARD_COLS = 8,
    MAX_GROUPS = 64,	//单次扫描最多分出的组数
    MAX_CELLS = 64,		//一轮最多涉及的格数（整盘）
    MAX_ROUNDS = 50		//级联轮数上限
};

typedef enum {
    GEM_RED, GEM_GREEN, GEM_YELLOW, GEM_PURPLE, GEM_BLUE, GEM_EMPTY
} GemColor;	//宝石颜色，GEM_EMPTY 表示空格

typedef enum {
    SPECIAL_NONE, SPECIAL_LINE_H, SPECIAL_LINE_V, SPECIAL_BOMB, SPECIAL_RAINBOW
} Special;	//特殊宝石：无 / 横线 / 竖线 / 炸弹 / 彩虹

//单格宝石
typedef struct {
    uint8_t color;		//GemColor
    uint8_t special;	//Special
} Gem;

typedef struct { int r, c; } Pos;	//棋盘坐标，从0开始，{-1,-1}表示无

//一次匹配分出的组
typedef struct {
    GemColor color;			//这组的颜色
    Pos cells[MAX_CELLS];	//组内所有格子
    int cellCount;
    Special spawn;			//消除后生成的特殊宝石
    Pos spawnPos;			//生成位置：组内按(r,c)排序取中间格
} MatchGroup;

//扫描结果：所有组 + 去重后的总格数
typedef struct {
    MatchGroup groups[MAX_GROUPS];	//按组内最小格升序排列
    int groupCount;
    Pos cells[MAX_CELLS];			//所有组的并集，已去重
    int cellCount;
} MatchResult;

typedef struct {
    Gem cells[BOARD_ROWS][BOARD_COLS];
} BoardState;	//棋盘快照

typedef struct {
    Gem grid[BOARD_ROWS][BOARD_COLS];
    uint32_t rng;	//棋盘自己的随机数状态，同seed结果一致
} BoardModel;

//级联中的一轮
typedef struct {
    int round;				//从1开始
    Pos cleared[MAX_CELLS];	//本轮清除的格，含特殊宝石扩散，已去重
    int clearedCount;
    Pos spawns[MAX_CELLS];	//本轮生成的特殊宝石位置
    int spawnCount;
    BoardState before;		//本轮消除前
    BoardState after;		//本轮下落补充后
    int score;				//本轮得分
    int combo;				//本轮倍率，见 docs/拓展功能/02-积分.md
} CascadeStep;

typedef struct {
    CascadeStep steps[MAX_ROUNDS];
    int stepCount;
    int totalScore;	//所有轮得分之和
} CascadeResult;

//关卡配置
typedef struct {
    const char* name;	//关卡名
    int targetScore;	//过关分数
    int moves;			//步数
    uint32_t seed;		//随机种子
    int goalColor;		//收集目标颜色（GemColor 0~4），goalCount<=0时忽略
    int goalCount;		//需要收集的颗数，<=0表示按原分数目标规则
    int star2;			//2星边界（分数关为得分，收集关为收集颗数）；<=0时回退比例公式
    int star3;			//3星边界（同上）；<=0时回退比例公式
} LevelConfig;

typedef enum {
    PHASE_IDLE, PHASE_ANIMATING, PHASE_LEVEL_CLEAR, PHASE_GAME_OVER
} Phase;	//回合状态：空闲 / 播动画 / 过关 / 失败

//HUD 显示用的状态
typedef struct {
    int level;
    int score;
    int target;		//本关目标分
    int movesLeft;
    Phase phase;
    Pos selected;	//当前选中的格，未选中为{-1,-1}
    int goalColor;		//收集目标颜色（GemColor 0~4）；分数目标关为 0
    int goalCount;		//需要收集的颗数；0 表示分数目标关
    int goalCollected;	//本关已收集的颗数；分数目标关恒为 0
} HudState;

typedef enum {
    TURN_NONE, TURN_INVALID_SWAP, TURN_DONE
} TurnKind;	//一次操作的结果：无 / 非法交换 / 完成

//一次操作的报告，View 按这个播动画
typedef struct {
    TurnKind kind;
    Pos a;					//交换的两格
    Pos b;
    BoardState boardBefore;	//交换前的棋盘，给交换动画用
    CascadeStep steps[MAX_ROUNDS];
    int stepCount;
    int gained;				//本次操作得分
} TurnReport;

#ifdef __cplusplus
}
#endif
#endif

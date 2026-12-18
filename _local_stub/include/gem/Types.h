/* include/gem/Types.h */
#ifndef GEM_TYPES_H
#define GEM_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    BOARD_ROWS = 8,
    BOARD_COLS = 8,
    MAX_GROUPS = 64,
    MAX_CELLS  = 64,
    MAX_ROUNDS = 50
};

typedef enum {
    GEM_RED, GEM_GREEN, GEM_YELLOW, GEM_PURPLE, GEM_BLUE, GEM_EMPTY
} GemColor;

typedef enum {
    SPECIAL_NONE, SPECIAL_LINE_H, SPECIAL_LINE_V, SPECIAL_BOMB, SPECIAL_RAINBOW
} Special;

typedef struct {
    uint8_t color;      /* GemColor */
    uint8_t special;    /* Special */
} Gem;

typedef struct { int r, c; } Pos;

typedef struct {
    GemColor color;
    Pos cells[MAX_CELLS];
    int cellCount;
    Special spawn;
    Pos spawnPos;
} MatchGroup;

typedef struct {
    MatchGroup groups[MAX_GROUPS];
    int groupCount;
    Pos cells[MAX_CELLS];       /* 所有组的并集，去重 */
    int cellCount;
} MatchResult;

typedef struct {
    Gem cells[BOARD_ROWS][BOARD_COLS];
} BoardState;

typedef struct {
    Gem grid[BOARD_ROWS][BOARD_COLS];
    uint32_t rng;
} BoardModel;

typedef struct {
    int round;                  /* 从 1 开始 */
    Pos cleared[MAX_CELLS];     /* 本轮清除格，含特殊宝石扩散，去重 */
    int clearedCount;
    Pos spawns[MAX_CELLS];      /* 本轮生成的特殊宝石位置 */
    int spawnCount;
    BoardState before;          /* 本轮消除前 */
    BoardState after;           /* 本轮下落补充后 */
    int score;                  /* 本轮得分 */
    int combo;                  /* 本轮倍率 */
} CascadeStep;

typedef struct {
    CascadeStep steps[MAX_ROUNDS];
    int stepCount;
    int totalScore;
} CascadeResult;

typedef struct {
    const char* name;
    int targetScore;
    int moves;
    uint32_t seed;
} LevelConfig;

typedef enum {
    PHASE_IDLE, PHASE_ANIMATING, PHASE_LEVEL_CLEAR, PHASE_GAME_OVER
} Phase;

typedef struct {
    int level;
    int score;
    int target;
    int movesLeft;
    Phase phase;
    Pos selected;               /* 未选中时为 {-1,-1} */
} HudState;

typedef enum {
    TURN_NONE, TURN_INVALID_SWAP, TURN_DONE
} TurnKind;

typedef struct {
    TurnKind kind;
    Pos a;
    Pos b;
    BoardState boardBefore;     /* 交换前的棋盘，用于交换动画 */
    CascadeStep steps[MAX_ROUNDS];
    int stepCount;
    int gained;
} TurnReport;

#ifdef __cplusplus
}
#endif
#endif

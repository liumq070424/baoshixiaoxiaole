#include "gem/GameController.h"
#include "gem/MatchEngine.h"
#include<string.h>
#include<stdlib.h>
#define UNDO_CAP 64   /* 撤销栈容量 */

/* 一条撤销记录：一次合法交换前的状态 */
typedef struct {
    BoardState board;   /* 交换前棋盘快照 */
    int score;          /* 交换前分数 */
    int movesLeft;      /* 交换前剩余步数 */
    int goalCollected;  /* 交换前已收集颗数（拓展功能06） */
} UndoEntry;

/* 定长数组 + 栈顶指针 */
typedef struct {
    UndoEntry entries[UNDO_CAP];
    int count;          /* 已存条数：栈顶 = entries[count-1]，空栈 count == 0 */
} UndoStack;
static void undo_clear(UndoStack* s) {
    s->count = 0;
}
static int  undo_pop(UndoStack* s, UndoEntry* out) {/* 弹出到 *out；空栈返回 0 */
    if (s->count==0) {
        return 0;
    }
    *out = s->entries[s->count-1];
    s->count--;
    return 1;
}
static void undo_push(UndoStack* s, UndoEntry e) {
    if (s->count == UNDO_CAP) {
        for (int i = 1; i < UNDO_CAP; i++) {
            s->entries[i - 1] = s->entries[i];
        }
        s->count--;
    }
    s->entries[s->count] = e;
    s->count++;
}
static void report_clear(TurnReport* r)
{
    r->kind = TURN_NONE;
    r->a.r = -1;
    r->a.c = -1;
    r->b.r = -1;
    r->b.c = -1;
    r->stepCount = 0;
    r->gained = 0;
}
struct GameController {
    LevelConfig* levels;/* 关卡表副本，destroy 时释放 */
    int levelCount;         /* 关卡数 */
    int level;              /* 当前关下标，0 起 */
    BoardModel board;       /* 当前棋盘 */
    int score;              /* 当前分数 */
    int movesLeft;          /* 剩余步数 */
    int goalCollected;      /* 当前已收集的目标颜色颗数（拓展功能06） */
    Phase phase;            /* 当前阶段 */
    Pos selected;           /* 已选格；无选中为 {-1,-1} */
    UndoStack undo;         /* 撤销栈（A-D1） */
    TurnReport lastReport;  /* 最近一回合报告 */
};

/* ===== 拓展功能 04：自动洗牌（docs/拓展功能/04-自动洗牌.md） ===== */
#define SHUFFLE_MAX_TRIES 100   /* 重排次数上限，防止极端情况下死循环 */

/* ===== 拓展功能 06：收集目标关卡（docs/拓展功能/06-收集目标关卡.md） ===== */

/* 当前关卡的收集目标颗数；goalCount <= 0 时返回 0，表示分数目标关 */
static int ctrl_goal_count(const GameController* c)
{
    return c->levels[c->level].goalCount > 0 ? c->levels[c->level].goalCount : 0;
}

/* 当前关卡的收集目标颜色；分数目标关返回 0（红），越界值按 0 处理 */
static int ctrl_goal_color(const GameController* c)
{
    int color;
    if (ctrl_goal_count(c) <= 0) {
        return (int)GEM_RED;
    }
    color = c->levels[c->level].goalColor;
    if (color < (int)GEM_RED || color > (int)GEM_BLUE) {
        return (int)GEM_RED;
    }
    return color;
}

/* 统计一次合法回合的 CascadeResult 中清除的 goalColor 宝石颗数：
   逐轮遍历 cleared，按该轮 before 快照里的颜色计数；分数目标关恒返回 0 */
static int ctrl_count_goal_cleared(const GameController* c, const CascadeResult* cas)
{
    int goalCount = ctrl_goal_count(c);
    int color = ctrl_goal_color(c);
    int total = 0;

    if (goalCount <= 0) {
        return 0;
    }
    for (int i = 0; i < cas->stepCount; i++) {
        const CascadeStep* step = &cas->steps[i];
        for (int k = 0; k < step->clearedCount; k++) {
            Pos p = step->cleared[k];
            if (board_in_bounds(p.r, p.c) &&
                (int)step->before.cells[p.r][p.c].color == color) {
                total++;
            }
        }
    }
    return total;
}

/* 当前盘面是否存在合法交换：原样转调 match_find_hint（只读，不动棋盘与 rng） */
static int ctrl_has_legal_move(const GameController* c)
{
    Pos a, b;
    return match_find_hint(&c->board, &a, &b);
}

/* 盘面无合法交换时自动重排盘面：
   把棋盘 rng 推进一步作为新种子，调用 board_init 重排，直到新盘面有合法交换
   （最多尝试 SHUFFLE_MAX_TRIES 次，仍找不到就保留最后一次的重排结果）；
   洗牌不扣步数、不改分数，洗牌前的撤销记录全部作废 */
static void ctrl_ensure_legal_move(GameController* c)
{
    int tries;

    if (ctrl_has_legal_move(c)) {
        return;   /* 有解：不做任何事 */
    }
    for (tries = 0; tries < SHUFFLE_MAX_TRIES; tries++) {
        uint32_t seed = c->board.rng * 1664525u + 1013904223u;   /* 推进棋盘 rng 一步 */
        board_init(&c->board, seed);                              /* 用新种子重排盘面 */
        if (ctrl_has_legal_move(c)) {
            break;   /* 洗出一个有解的盘面，结束重排 */
        }
    }
    undo_clear(&c->undo);   /* 洗牌前的撤销记录作废 */
}
GameController* controller_create(const LevelConfig* levels, int levelCount) {
    GameController* c;
    int i;
    /*1)非法参数*/
    if (levels == NULL || levelCount <= 0) {
        return NULL;
    }
    /*2)分配控制器本体*/
    c = (GameController*)malloc(sizeof(GameController));
    if (c == NULL) {
        return NULL;
    }
    memset(c, 0, sizeof(*c));/* 全部字段先清零 */
      /*3)分配并拷贝关卡表*/
    c->levels = (LevelConfig*)malloc((size_t)levelCount * sizeof(LevelConfig));
    if (c->levels == NULL) {
        free(c);
        return NULL;
    }
    /*4)拷贝配置、记下关卡数*/
    for (i = 0; i < levelCount; i++) {
        c->levels[i] = levels[i];
    }
    c->levelCount = levelCount;
    /*5)直接开第一关，初始化逻辑不用再写一遍*/
    controller_start_level(c, 0);
    return c;
}
void controller_destroy(GameController* c) {
    if (c == NULL) {
        return;
    }
    free(c->levels);/*先释放关卡表副本，再释放控制器本体*/
    free(c);
}
void controller_start_level(GameController* c, int idx) {
    if (c == NULL) {
        return;
    }
    if (idx < 0 || idx >= c->levelCount) { /*下标越界：忽略*/
        return;
    }
    c->level = idx;
    board_init(&c->board,c->levels[idx].seed);/*用本关 seed生成新盘面*/
    ctrl_ensure_legal_move(c);/*拓展功能04：初始盘面无合法交换时自动洗牌*/
    c->score = 0;
    c->movesLeft = c->levels[idx].moves;
    c->goalCollected = 0;/*拓展功能06：新开一关收集计数清零*/
    c->phase = PHASE_IDLE;
    c->selected.r = -1;
    c->selected.c = -1;
    undo_clear(&c->undo); /*新开一关，旧撤销记录作废*/
    report_clear(&c->lastReport); /*最近一次操作报告也清空*/
}
void controller_restart_level(GameController* c) {
    if (c == NULL) {
        return;
    }
    controller_start_level(c, c->level);/*同一个seed重开本关*/
}
void controller_next_level(GameController* c) {
    if (c == NULL) {
        return;
    }
    if (c->phase != PHASE_LEVEL_CLEAR) {   /*只有过关后才有效*/
        return;
    }
    if (c->level + 1 >= c->levelCount) {   /*已经是最后一关*/
        return;
    }
    controller_start_level(c, c->level + 1);
}

const BoardModel* controller_board(const GameController* c) {
    if (c == NULL) {
        return NULL;
    }
    return &c->board;
}
HudState controller_hud(const GameController* c) {
    HudState h;
    memset(&h, 0, sizeof(h));   /*先清零，selected默认{-1,-1}*/
    h.selected.r = -1;
    h.selected.c = -1;
    if (c == NULL) {
        return h;
    }
    h.level = c->level;
    h.score = c->score;
    h.target = c->levels[c->level].targetScore;
    h.movesLeft = c->movesLeft;
    h.phase = c->phase;
    h.selected = c->selected;
    h.goalColor = ctrl_goal_color(c);
    h.goalCount = ctrl_goal_count(c);
    h.goalCollected = (h.goalCount > 0) ? c->goalCollected : 0;
    return h;
}
const TurnReport* controller_last_report(const GameController* c) {
    if (c == NULL) {
        return NULL;
    }
    return &c->lastReport;
}
void controller_select_cell(GameController* c, Pos p) {
    Pos sel;
    if (c == NULL) {
        return;
    }
    if (c->phase != PHASE_IDLE) {/* 只有空闲阶段接受点击 */
        return;
    }
    if (!board_in_bounds(p.r, p.c)) { /* 规则5：越界->忽略，状态不变 */
        return;
    }
    sel = c->selected;
    if (sel.r < 0 || sel.c < 0) { /* 规则1：还没选中->选中p */
        c->selected = p;
        return;
    }
    if (sel.r == p.r && sel.c == p.c) { /* 规则2：点同一格->取消选中 */
        c->selected.r = -1;
        c->selected.c = -1;
        return;
    }
    if (board_are_adjacent(sel, p)) { /* 规则3：相邻->尝试交换，然后清空选中 */
        controller_try_swap(c, sel, p);
        c->selected.r = -1;
        c->selected.c = -1;
        return;
    }
    c->selected = p;/* 规则4：不相邻的另一格-> 改选 p */
}
void controller_undo(GameController* c) {
    UndoEntry e;
    if (c == NULL) {
        return;
    }
    if (c->phase != PHASE_IDLE) {   /*动画中、过关、失败时都不能撤销*/
        return;
    }
    if (!undo_pop(&c->undo, &e)) {  /*栈空：没有可撤销的，直接返回*/
        return;
    }
    board_restore(&c->board, e.board);
    c->score = e.score;
    c->movesLeft = e.movesLeft;
    c->goalCollected = e.goalCollected;
    c->selected.r = -1;
    c->selected.c = -1;
    c->phase = PHASE_IDLE;
    report_clear(&c->lastReport);   /* 清掉上一回合的报告 */
}

int controller_hint(const GameController* c, Pos* a, Pos* b) {
    if (c == NULL) {
        return 0;
    }
    return match_find_hint(&c->board, a, b);   /*原样转调匹配引擎*/
}

/* B-D1:相邻两格尝试交换。
   先在棋盘副本上试换并扫描，不构成匹配就是非法交换：真实棋盘不动，只写回滚报告，返回 0；
   构成匹配才是合法交换：压撤销栈、在真实棋盘上交换并跑完整个级联，写回合报告，返回 1 */
int controller_try_swap(GameController* c, Pos a, Pos b) {
    BoardState before;
    BoardModel copy;
    MatchResult mr;
    CascadeResult cas;
    UndoEntry entry;

    if (c == NULL) {
        return 0;
    }
    if (c->phase != PHASE_IDLE) {   /* 只有空闲阶段才能交换 */
        return 0;
    }
    if (!board_are_adjacent(a, b)) {   /* 不相邻或越界：直接返回 0 */
        return 0;
    }

    before = board_snapshot(&c->board);   /* 交换前盘面，报告和撤销记录都要用 */

    /* 0) 拓展功能：两格是双彩虹时，即使不构成普通三连也判为合法交换 */
    if (match_is_rainbow_pair(&c->board, a, b)) {
        entry.board = before;
        entry.score = c->score;
        entry.movesLeft = c->movesLeft;
        entry.goalCollected = c->goalCollected;
        undo_push(&c->undo, entry);

        match_resolve_rainbow_swap(&c->board, a, b, &cas);   /* 内部先交换，再清全屏并继续普通级联 */

        c->score += cas.totalScore;
        c->goalCollected += ctrl_count_goal_cleared(c, &cas);
        c->movesLeft--;

        report_clear(&c->lastReport);
        c->lastReport.kind = TURN_DONE;
        c->lastReport.a = a;
        c->lastReport.b = b;
        c->lastReport.boardBefore = before;
        c->lastReport.gained = cas.totalScore;
        c->lastReport.stepCount = cas.stepCount;
        for (int i = 0; i < cas.stepCount; i++) {
            c->lastReport.steps[i] = cas.steps[i];
        }

        c->phase = PHASE_ANIMATING;
        c->selected.r = -1;
        c->selected.c = -1;
        return 1;
    }

    /* 0) 拓展功能05：两颗相邻的行/列/炸弹宝石组合交换，即使不构成普通三连也判合法 */
    if (match_is_special_combo(&c->board, a, b)) {
        entry.board = before;
        entry.score = c->score;
        entry.movesLeft = c->movesLeft;
        entry.goalCollected = c->goalCollected;
        undo_push(&c->undo, entry);

        match_resolve_special_combo(&c->board, a, b, &cas);

        c->score += cas.totalScore;
        c->goalCollected += ctrl_count_goal_cleared(c, &cas);
        c->movesLeft--;

        report_clear(&c->lastReport);
        c->lastReport.kind = TURN_DONE;
        c->lastReport.a = a;
        c->lastReport.b = b;
        c->lastReport.boardBefore = before;
        c->lastReport.gained = cas.totalScore;
        c->lastReport.stepCount = cas.stepCount;
        for (int i = 0; i < cas.stepCount; i++) {
            c->lastReport.steps[i] = cas.steps[i];
        }

        c->phase = PHASE_ANIMATING;
        c->selected.r = -1;
        c->selected.c = -1;
        return 1;
    }

    /* 1) 在副本上试交换并扫描：match_find 只读，不改副本的 rng */
    copy = c->board;
    board_swap(&copy, a, b);
    match_find(&copy, &mr);

    /* 2) 非法交换：真实棋盘从未改动，只写报告给 View 播回弹动画 */
    if (mr.groupCount == 0) {
        report_clear(&c->lastReport);
        c->lastReport.kind = TURN_INVALID_SWAP;
        c->lastReport.a = a;
        c->lastReport.b = b;
        c->lastReport.boardBefore = before;
        return 0;   /* 不扣步数、不压撤销栈 */
    }

    /* 3) 合法交换：先压撤销栈（必须用交换前的分数与步数），再改真实状态 */
    entry.board = before;
    entry.score = c->score;
    entry.movesLeft = c->movesLeft;
    entry.goalCollected = c->goalCollected;
    undo_push(&c->undo, entry);

    board_swap(&c->board, a, b);              /* 真实交换 */
    match_resolve_cascade(&c->board, &cas);   /* 扫描->消除->特殊宝石扩散->下落补充->再扫描 */

    c->score += cas.totalScore;
    c->goalCollected += ctrl_count_goal_cleared(c, &cas);
    c->movesLeft--;

    /* 4) 填回合报告：steps 必须复制一份，cas 是局部变量，函数返回后失效 */
    report_clear(&c->lastReport);
    c->lastReport.kind = TURN_DONE;
    c->lastReport.a = a;
    c->lastReport.b = b;
    c->lastReport.boardBefore = before;
    c->lastReport.gained = cas.totalScore;
    c->lastReport.stepCount = cas.stepCount;
    for (int i = 0; i < cas.stepCount; i++) {
        c->lastReport.steps[i] = cas.steps[i];
    }

    c->phase = PHASE_ANIMATING;   /* 等 View 播完动画调 controller_finish_animation */
    c->selected.r = -1;
    c->selected.c = -1;
    return 1;
}

/* B-D2:View 播完动画后调用：清空报告，并按当前分数/步数决定下一阶段。
   关卡结束规则：步数用尽（movesLeft <= 0）时才结束关卡并结算等级；
   届时有完成目标（收集关看收集数、分数关看得分）进入 PHASE_LEVEL_CLEAR，否则 PHASE_GAME_OVER；
   星级/等级由 controller_stars 按最终得分与目标分比值划分。 */
void controller_finish_animation(GameController* c) {
    if (c == NULL) {
        return;
    }
    report_clear(&c->lastReport);   /* 报告用完就清掉，kind 回到 TURN_NONE */
    if (c->movesLeft <= 0) {
        int goalCount = ctrl_goal_count(c);
        int cleared = (goalCount > 0) ? (c->goalCollected >= goalCount)
                                      : (c->score >= c->levels[c->level].targetScore);
        c->phase = cleared ? PHASE_LEVEL_CLEAR : PHASE_GAME_OVER;
    } else {
        ctrl_ensure_legal_move(c);      /* 拓展功能04：回到空闲前，无合法交换则自动洗牌 */
        c->phase = PHASE_IDLE;          /* 步数未尽：回到空闲继续游戏 */
    }
}

/* 拓展功能：结算星级（1/2/3），只读：
   若关卡配置了 star2 / star3 边界（>0），则分数目标关以最终得分为值、收集目标关以最终收集颗数为值，
   value >= star3 得 3 星，>= star2 得 2 星，否则 1 星；
   未配置边界时回退原比例公式：按最终得分/收集颗数与基准值的比值（>=2 倍 3 星、>=1.5 倍 2 星、其余 1 星）。 */
int controller_stars(const GameController* c) {
    long long target;
    long long value;
    int goalCount;
    int star2, star3;
    if (c == NULL) {
        return 1;
    }
    goalCount = ctrl_goal_count(c);
    if (goalCount > 0) {
        target = goalCount;
        value = c->goalCollected;
    } else {
        target = c->levels[c->level].targetScore;
        value = c->score;
    }
    star2 = c->levels[c->level].star2;
    star3 = c->levels[c->level].star3;
    if (star2 > 0 || star3 > 0) {
        if (star3 > 0 && value >= star3) {
            return 3;
        }
        if (star2 > 0 && value >= star2) {
            return 2;
        }
        return 1;
    }
    if (target <= 0) {
        return 1;
    }
    if (value >= 2 * target) {
        return 3;
    }
    if (value * 2 >= 3 * target) {
        return 2;
    }
    return 1;
}

/* src/view/main.c —— 程序入口
 *
 * 只负责准备关卡表、创建控制器与视图并进入消息循环。
 * 加关卡：直接在 kLevels[] 末尾追加一行即可，数量自动计算，选关界面会自动多一张卡片。
 *
 * 同时提供 WinMain 与 main：无论 CMake 把 gem_game 建为窗口子系统还是控制台子系统
 * 都能正确链接。
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#include "GameView.h"
#include "gem/GameController.h"
#include "gem/Types.h"

/* 三关配置（12-21 按连击倍率 min(轮次,5)、新生成宝石规则与步数为 0 结算重新实跑 20 局 hint 模拟重定）：
 *   第1关 分数目标 650 分 / 15 步（seed 20261216）；20 局过关 16/20（80%），固定 seed 780/650；
 *   第2关 分数目标 1200 分 / 20 步（seed 20261240）；20 局过关 11/20（55%），固定 seed 1270/1200；
 *   第3关 收集目标：25 步内收集 25 颗紫色宝石（seed 20261237）；20 局过关 5/20（25%），固定 seed 恰好 25/25；
 *          等级按收集颗数划分，targetScore 仅保留在配置中。
 * 星级边界 star2/star3 来自 2026-12-21 三关各 100 轮普通玩家模拟试玩实验
 * （目标概率 1/2/3 星 = 15%/50%/35%，见 docs/试玩实验记录_20261221.md）：
 *   原实验边界 L1 得分 1810 / 2740、L2 2040 / 3640、L3 紫色 34 / 50；按 12-21 要求统一下调 10% 后：
 *   L1 1629 / 2466、L2 1836 / 3276、L3 31 / 45（34×0.9=30.6 取整 31）。
 * 收集目标关 goalCount > 0；分数目标关 goalColor / goalCount 填 0。 */
static const LevelConfig kLevels[] = {
    { "第1关", 650,  15, 20261216u, 0, 0, 1629, 2466 },
    { "第2关", 1200, 20, 20261240u, 0, 0, 1836, 3276 },
    { "第3关", 1300, 25, 20261237u, GEM_PURPLE, 25, 31, 45 }
};
#define LEVEL_COUNT ((int)(sizeof(kLevels) / sizeof(kLevels[0])))	/*关卡数量自动算*/

static int run_game(void)
{
    GameController* controller;
    GameView* view;
    int rc;

    controller = controller_create(kLevels, LEVEL_COUNT);
    if (!controller) {
        MessageBoxW(NULL, L"控制器创建失败。", L"宝石消消乐", MB_OK | MB_ICONERROR);
        return 1;
    }

    view = view_create(controller, kLevels, LEVEL_COUNT);
    if (!view) {
        controller_destroy(controller);
        MessageBoxW(NULL, L"窗口创建失败。", L"宝石消消乐", MB_OK | MB_ICONERROR);
        return 1;
    }

    rc = view_run(view);
    view_destroy(view);
    controller_destroy(controller);
    return rc;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow)
{
    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;
    return run_game();
}

int main(void)
{
    return run_game();
}

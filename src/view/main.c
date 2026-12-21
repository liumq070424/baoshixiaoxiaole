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

/* 三关配置（12-21 按 05/06 实跑 20 局 hint 模拟重定，见 docs/项目进度.md B-02）：
 *   第1关 分数目标 600 分 / 15 步（seed 20261216）；20 局过关 16/20，固定 seed 剩 3 步；
 *   第2关 分数目标 1000 分 / 20 步（seed 20261228）；20 局过关 10/20，固定 seed 剩 2 步；
 *   第3关 收集目标：25 步内收集 28 颗紫色宝石（seed 20261218），targetScore 1300 仅作星级参考；
 *          20 局过关 6/20，固定 seed 恰好 28/28 过关。
 * 收集目标关 goalCount > 0；分数目标关 goalColor / goalCount 填 0。 */
static const LevelConfig kLevels[] = {
    { "第1关", 600,  15, 20261216u, 0, 0 },
    { "第2关", 1000, 20, 20261228u, 0, 0 },
    { "第3关", 1300, 25, 20261218u, GEM_PURPLE, 28 }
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

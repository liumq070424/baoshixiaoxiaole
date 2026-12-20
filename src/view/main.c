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

/* 三关初始配置（任务卡：L1 800/15，L2 1500/20，L3 2500/25）
 * 最终数值由成员D按引擎实跑结果调整；seed 固定以保证同一关可复现。 */
static const LevelConfig kLevels[] = {
    { "第1关", 800,  15, 20261216u },
    { "第2关", 1500, 20, 20261217u },
    { "第3关", 2500, 25, 20261218u }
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

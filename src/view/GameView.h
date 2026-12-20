/* src/view/GameView.h —— 图形界面（纯 Win32 GDI 实现）
 *
 * 对外只暴露生命周期函数；View 只读控制器接口
 * （controller_board / controller_hud / controller_last_report），
 * 不自己计算消除规则，动画播完后调用 controller_finish_animation。
 * 主界面、选关、对局三个画面在 View 内部切换，外部不必关心。
 */
#ifndef GEM_GAME_VIEW_H
#define GEM_GAME_VIEW_H

#include "gem/GameController.h"
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GameView GameView;

/* 创建窗口与绘图资源并绑定控制器和关卡表（都不接管所有权，levels 在 View 存活期间必须一直有效）。
   levels 的每一项会出现在选关界面；失败返回 NULL。 */
GameView* view_create(GameController* controller, const LevelConfig* levels, int levelCount);

/* 释放全部绘图资源与窗口；不销毁 controller。 */
void view_destroy(GameView* v);

/* 进入消息与帧循环，窗口关闭后返回退出码。 */
int view_run(GameView* v);

/* A-C1：鼠标像素坐标转棋盘格。
   (boardX, boardY) 为棋盘左上角，cellSize 为单元格边长。
   落在棋盘外或第 8 格右/下边界外返回 {-1,-1}。 */
Pos view_pixel_to_cell(int x, int y, int boardX, int boardY, int cellSize);

#ifdef __cplusplus
}
#endif

#endif /* GEM_GAME_VIEW_H */

/* src/view/GameView.h —— 成员C：图形界面（纯 Win32 GDI 实现）
 *
 * 对 main.c 只暴露三个生命周期函数；View 只读控制器接口
 * （controller_board / controller_hud / controller_last_report），
 * 不自己计算消除规则，动画播完后调用 controller_finish_animation。
 */
#ifndef GEM_GAME_VIEW_H
#define GEM_GAME_VIEW_H

#include "gem/GameController.h"
#include "gem/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GameView GameView;

/* 创建窗口与绘图资源并绑定控制器（不接管 controller 的所有权）。
   失败返回 NULL。 */
GameView* view_create(GameController* controller);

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

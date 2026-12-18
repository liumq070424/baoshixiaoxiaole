# 宝石消消乐（baoshixiaoxiaole）

8×8 三消游戏，C99 核心 + EasyX 图形界面，四人团队协作开发。

## 文档

- [接口约定](docs/接口约定.md)：公共类型、四个模块的 C 接口与行为规则
- [分工与任务卡](docs/分工与任务卡.md)：成员分工、DDL、提交方式
- [角色认领](docs/角色认领.md)：四个角色公开认领表与认领流程
- [任务拆分与分配](docs/任务拆分与分配.md)：结合开发者画像的小项拆分（可独立完成 / 必须 AI 辅助）
- [GitHub PR 格式要求](docs/GitHub_PR格式要求_20261215.md)：分支、PR 标题与正文格式
- [项目进度](docs/项目进度.md)：里程碑、模块状态、Bug 登记
- [界面自测清单](docs/ui-checklist.md)：成员C 的十项自测记录
- [拓展功能](docs/拓展功能/)：在原基础功能上新增的拓展玩法与接口说明，欢迎成员认领实现
- `docs/reference/`：课程项目说明 PDF、PR 格式要求原件 docx

## 构建

```bash
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

三个目标：

| 目标 | 内容 | 依赖 |
| --- | --- | --- |
| `gem_core` | BoardModel / MatchEngine / GameController 静态库 | 纯 C99，无图形库 |
| `gem_tests` | 控制台测试程序 | gem_core |
| `gem_game` | EasyX 窗口程序 | gem_core + EasyX |

## 协作流程

> **协作提醒**：请及时在《[角色认领](docs/角色认领.md)》表认领角色；开始修改前先拉取并合并最新 `main`；完成小项后及时提交更新，并在《[项目进度](docs/项目进度.md)》中更新自己模块的进度。

1. 接受仓库邀请后 clone，安装 Git 与 VS Code。
2. 每人维护自己的长期开发分支（如 `board_dev`、`view_dev`、`controller_dev`），只改自己负责的文件。
3. 完成后先合并最新 `origin/main`，push 到自己的分支，向 `main` 提 PR（格式见 PR 格式要求文档）。
4. 组长 review 后合并，成员各自同步最新 `main`。

## 拓展功能

鼓励大家在基础功能之上继续提出好的创新点，有余力的同学可以认领并实现拓展功能。拓展功能由大家一起完成，不限定必须由某个成员完成。相关文档放在 `docs/拓展功能/` 目录下，每个 Markdown 文件只描述一个拓展功能（例如 `01-特殊宝石.md`、`02-积分.md`）。

写作规范：

- **结构规范**：每个拓展功能文件必须包含六个部分：**功能名**、**提出者**、**具体功能详述**、**任务认领**、**实际实现者**、**实际实现与预期的区别**；其中「任务认领」「实际实现者」「实际实现与预期的区别」初始留空，后续由认领人/实现者填写。
- **详述内容**：在基础功能上新增或调整拓展功能时，既要写清**原有基础部分**的规则，也要写清**本次拓展部分**的规则，并具体说明**新的接口规范**（新增或调整的函数签名、类型、字段含义与行为约定）。
- **提出者写法**：写明「基础部分提出者 + 拓展部分提出者」，并分别标注清楚基础部分和拓展部分各自由谁提出，例如：
  - 基础部分：XXX
  - 拓展部分：YYY
- **与原规范的关系**：若拓展功能调整了《接口约定》或《任务拆分与分配》中的原有规则，应同步修改原规范，或删除冲突部分并链接到对应的拓展功能文档。

## 目录结构

```
baoshixiaoxiaole/
├─ include/gem/        Types.h, BoardModel.h, MatchEngine.h, GameController.h
├─ src/core/           BoardModel.c, MatchEngine.c, GameController.c
├─ src/view/           main.c, GameView.h, GameView.c
├─ tests/              Test.h, test_main.c, test_board.c, test_match.c, test_controller.c
├─ docs/               接口约定、分工与任务卡、任务拆分与分配、项目进度、ui-checklist、拓展功能/、reference/
└─ CMakeLists.txt
```

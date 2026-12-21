# 试玩实验记录数据

本目录保存在 GitHub 的试玩实验汇总记录（每步 JSON 明细约 17 MB，保存在本地 `_scratch/`，未入库）：

| 文件 | 说明 |
| --- | --- |
| `100轮_summary.csv` / `100轮_trials_L{1,2,3}.jsonl` | 2026-12-21 首轮每关 100 局普通玩家模拟试玩（`docs/试玩实验记录_20261221.md`） |
| `500轮_summary.csv` / `500轮_trials_L{1,2,3}.jsonl` | 2026-12-21 每关 500 局模拟试玩与 BUG 巡检（`docs/试玩实验记录_20261221_500轮.md`） |
| `500轮_stats.txt` | 全局巡检统计（步数、轮数、新生成宝石数、混合/纯新匹配组数、异常数） |
| `500轮_anomalies.txt` | 巡检异常记录（本轮为空，0 异常） |

字段说明：
- `summary.csv`：`level,trial_id,final_score,steps_used,remaining_moves,max_combo,special_created,mistake_count,purple_collected,final_phase,stars,...`
- `trials_L*.jsonl`：每局结算 JSON（`trial_id / final_score / steps_used / remaining_moves / max_combo / special_created / mistake_count`）
- 每步 JSON 明细（`steps_L*.jsonl`，字段 `trial_id / agent_profile / step / candidates / chosen_move / selection_prob / epsilon / mistake_flag / fatigue / current_score`）体量较大，保存在本地 `_scratch/试玩实验/` 与 `_scratch/试玩实验_500/`，未提交到仓库。

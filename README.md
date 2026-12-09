# HexChess

面向 Botzone 11×11 Hex 的单文件 Bot。T0 基线使用 UCT 和随机模拟。红方从 `(1, 2)`（C2）开局，身份由简化交互历史的首条请求确定。

## 编译与验证

以下命令适用于 PowerShell。从项目根目录运行。Botzone 提交文件为 `main.cpp`。

```powershell
g++ -std=c++17 -O2 -D_BOTZONE_ONLINE main.cpp -o hexbot.exe
```

定义 `_BOTZONE_ONLINE` 时使用标准输入输出。本地原有的 `in.txt` 和 `out.txt` 模式可以通过省略该宏使用。

在同一局面分别测固定模拟次数和固定时间。统计写入标准错误，着法写入标准输出。

```powershell
'1 1 2' | .\hexbot.exe --seed 42 --simulations 2000 --stats
'1 1 2' | .\hexbot.exe --seed 42 --time-ms 900 --stats
```

默认时间为 900 毫秒，从决策入口计时。传入 `--simulations` 后使用固定模拟次数，同时传入 `--time-ms` 时以先达到的预算为准。搜索树上限为 150,000 个节点。相同可执行文件、局面和种子可复现固定次数的结果。

## 换色对战

```powershell
g++ -std=c++17 -O2 -D_BOTZONE_ONLINE init.cpp -o hexbot-random.exe
python tools/match.py --candidate ./hexbot.exe --opponent ./hexbot-random.exe --candidate-arg=--seed --candidate-arg='{seed}' --candidate-arg=--simulations --candidate-arg=300 --pairs 100 --seed 42
```

每对从 C2 开始各下一局，候选 Bot 分别执红和执蓝。`--candidate` 和 `--opponent` 都必须指定使用标准输入输出的可执行文件。用 `--candidate-arg` 和 `--opponent-arg` 逐项传递选手参数。裁判检查每一步是否合法、判定胜负、逐局写入 JSONL 棋谱，并报告总胜率、红蓝分项胜率和按整对重采样的 95% 区间。每步默认有 2 秒进程超时，可用 `--timeout` 调整。

一轮对战全部结束后，裁判用本轮棋谱替换 `test/latest-match.jsonl`。实验中断时保留上一次完整棋谱。可用 `--records` 指定另一个输出路径。

示例的随机选手来自项目已有的 `init.cpp`。它按系统时间播种，因此裁判的 `--seed` 可以复现分配给选手的种子，但这份随机选手的着法会随运行时间变化。

T0 修改前、重构后的版本保存在 Git 提交 `ae198af6795991188f3484ac30b72c1c3c18cb3f`。本地副本为 `test/main-before-t0.cpp`。可用以下命令重建副本并和当前版本比赛。

```powershell
python -c "from pathlib import Path; import subprocess; p = Path('test/main-before-t0.cpp'); p.parent.mkdir(exist_ok=True); p.write_bytes(subprocess.check_output(['git', 'show', 'ae198af6795991188f3484ac30b72c1c3c18cb3f:main.cpp']))"
g++ -std=c++17 -O2 -D_BOTZONE_ONLINE test/main-before-t0.cpp -o test/hexbot-before-t0.exe
python tools/match.py --candidate ./hexbot.exe --opponent ./test/hexbot-before-t0.exe --candidate-arg=--seed --candidate-arg='{seed}' --pairs 2 --seed 42
```

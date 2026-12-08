# 全功能 TUI 与统一规划格式

`field-tui` 与 `fan-tui` 使用同一个模块菜单，支持 Windows / Linux。
不带参数启动，用方向键、Enter 或 **1–8** 选择模块；**F4 / M** 返回菜单。终端至少 80 × 24，推荐 120 × 32。

```powershell
& 'D:\Github\Ingress-Field-Design\build-fan\field-tui.exe'
```

## 所有模块的统一输入

全部模块接受以下输入，文件使用 UTF-8，可带 BOM：

- **Maxfield Portal Exporter TXT**：`名称; Intel URL; 可选 Key 库存; 可选 SBUL`，Portal ID 从 0 按记录顺序分配；支持 `EXISTING_LINK; 起点ID; 终点ID`。
- **Bookmarks JSON**：保留原有兼容模式。
- **统一 Plan JSON / fan-result.txt**：保留全部 Portal、编号、库存、SBUL、已有线，以及 HCF 结构元数据。可以将一个模块的输出直接送入另一个模块。规划中的新建步骤不会被误当成已经建好的真实连线。

普通 Portal 数据没有 HCF 编号时，**RESWUE 和 SingleWork 会先生成所选层数的 HCF 结构**。
SingleWork 读取现成统一 Plan 时，直接优化该规划的执行，不必重新搜索 HCF。
原有带 A1/A2/A3/B1 等编号的 HCF Bookmarks 仍能直接使用，Portal TXT 不需要伪造 GUID 或手工添加节点编号。

| 菜单 | 场形 / 功能 | 需要设置 |
| --- | --- | --- |
| 1. FanField | 所有其他点直连指定锚点，最大化新增 AP | Enter 选锚点 |
| 2. BAF | 固定底边的嵌套多重场 | `1`、`2` 标记两个底边端点 |
| 3. HCF | 均匀多层场 | `L` 选择 3–7 层 |
| 4. MoreKeys | 按多钥匙点分类筛选的 HCF | Space 标记 K 点，`L` 选层数 |
| 5. MultField | 底边两侧的多重场 | `1`、`2` 标记 A/B 组，`0` 还原候选点 |
| 6. TriField | 轮换底边、向内收缩的三角场链 | 普通候选点，最多 400 个 |
| 7. RESWUE | HCF 执行规划与 RESWUE 补充数据 | Portal 输入时用 `L` 指定 HCF 层数 |
| 8. SingleWork | 单人执行与步行路线优化 | 可直接导入 Plan；Portal 输入时先生成 HCF |

BAF 要求恰好两个端点。MultField 的 A/B 组可含多个点，还须有普通候选点；旧搜索用各组点检验兼容性，原生场图以组内首点作为底边。
MoreKeys 仍保留原有的分类筛选逻辑，不保证使用全部 K 点。
HCF 至少需要 7 点做 3 层、16 点做 4 层、367 点做 7 层；支持最多 1000 个候选点。
JSON 中的 `idA`、`idB`、`idMoreKeys` 可预设角色，统一 Plan 也会保存本次模块设置。

## 统一输出

每个模块和每份候选方案都使用同一套七个文件：

| 文件 | 内容 |
| --- | --- |
| `fan-result.txt` | Bookmarks JSON、DrawTools JSON、Plan JSON 三部分 |
| `agent_assignments.txt` | Overlay 的有序总行动表 |
| `agent_1_assignment.txt` | 同一份 Agent 1 行动表 |
| `agent_assignments.csv` | Overlay 六列 CSV，列名及顺序保持不变 |
| `walking-route.txt` | 按访问次序列出的补钥匙、连线任务和累计距离 |
| `walking-route.csv` | 访问编号、Portal、补钥匙、对应 Link 步骤及距离 |
| `walking-route.drawtools.json` | 可导入 IITC 的绿色步行示意折线 |

Exporter TXT 没有真实 GUID，Bookmarks 目录保持为空；地图使用 DrawTools，Overlay 依赖编号与名称。
Plan 中的 `ref` 用于内部关联；`guid=null` 不会被内部引用冒充真实 GUID。
`portals` 保存全部输入，`selected` 标记本次使用的点，`number` 与 `inputId` 均可追溯，库存和 SBUL 会保留到后续模块。

HCF 等模块可有多份候选。每份可执行方案写入 `solution-N/`，同样有七个标准文件；任务目录根部放选中的方案。
FanField 保持 AP 优先目标；其余模块先满足请求的场形与成场条件，再选择预计步行距离更短的方案。交叉、场下长链、出链容量等条件不满足的方案会记录原因并排除；无可执行方案时明确报错。
已有线保持原方向，不重复计入行动和钥匙需求；输入中提供的约束不会被静默清除。

RESWUE 另有 `reswue.json`：缺真实 GUID 或超出原生 v1 六层范围时，`available=false`，标准执行规划仍可使用。
原生 RESWUE 的分阶段方向与优化行动表是不同用途；现场执行以标准 Overlay 清单为准。
SingleWork 另有可读的 `act.txt`，内容来自同一份优化后的访问与连线清单。

## 步行路线如何优化

距离按 **Portal 间球面直线距离**估算，默认自由选择起点，最终停在最后一个连线地点，不默认返回起点。
不查询道路、桥梁、围墙或通行条件，因此距离不能作为实际道路导航距离。

1. 已有 Key 库存视为执行者已经携带的库存。
2. 先规划访问缺钥匙 Portal 的路线，收集 `keysToFarm = max(0, keysRequired - keysAvailable)`。
3. 对已选连线方向做满足成场依赖的顺序优化，到每条 Link 的起点执行。访问记录的 `linkSteps` 对应 Overlay 的 LinkNum；同一 Portal 可能因补钥匙与后续连线被访问多次。
4. 重排时保留各三角形的闭合边，并保证场内起点的长链先于覆盖它的场。目标场、AP 与出链容量不会为了缩短移动而被破坏。
5. 在这些约束下尝试多个就近执行顺序；补钥匙路线使用小规模动态规划或最近邻加 2-opt。最终距离不高于该规划的原执行顺序基线；基线采用同样的起点条件，也计入补钥匙移动。

这是启发式的整体执行路线优化，**不保证全局最短步行路线**。
`walkingRoute` 给出 `distanceKm`、`baselineDistanceKm`、`savedDistanceKm`、`startInputId` 和逐站 `visits`。
距离包括先补钥匙再连线的移动，不包含补钥匙耗时；没有建模背包容量、道路障碍和 Portal 等级带来的实际连线距离上限。
`OPTIMAL` / `optimal` 是 **AP 上限证明**，不表示步行路线最短；旧模块的 AP 上限范围是选定场图，FanField 的范围是固定锚点与全点约束。

## TUI 操作

1. **F2 / O** 选输入文件。文件浏览器支持方向键、Enter、Backspace；`P` 手工输入路径。支持中文、空格。
2. 用方向键选 Portal，`/` 筛选，Enter 结束筛选，Esc 清除；按模块角色键设置端点、分组或 K 点。
3. **S** 把高亮 Portal 设为步行起点，**X** 恢复自由起点。起点与 FanField 锚点可以不同。
4. 在 HCF / MoreKeys / RESWUE / SingleWork 中按 **L** 选择 HCF 层数。其他模块工作区的 **W** 可选一条 DrawTools 路线作为额外候选提示；程序仍会按成场约束优化，不强制照抄该路线。
5. **F3 / D** 设置输出根目录。FanField 默认 `fan-output`，其他模块默认 `field-output`。
6. FanField 中 Enter 选锚点、**F5** 预览、**F6** 导出七个文件；Tab 在地图、连线、钥匙、步行路线四个视图间切换。
7. 其他模块中 **F5 / R** 校验并执行，创建独立目录如 `hcf-0001`。场图搜索和执行路线计算都运行在子进程中；**C / Esc** 取消，**Q / Ctrl+C** 取消并退出。
8. 完成后 Tab 切换日志 / 结果，方向键选文件，Enter 查看，PgUp/PgDn 翻页，Esc 返回。打开 `walking-route.txt` 可直接查看逐站安排；打开统一报告后按 **I** 可将它作为下一模块输入。

每次任务保留 `request.json`、搜索日志 `log.txt`、路线规划日志 `planner-log.txt` 与 `work/` 输入快照。
取消任务保留日志和工作文件，但不会标为成功。界面查看器最多显示前 2 MiB，完整文件留在磁盘。
预览和 `--snapshot` 不会创建任务输出。

## 命令行与样例

所有公开算法程序也使用统一输入输出，旧实现作为随包分发的内部 `*-engine` 工具：

```powershell
$inputFile = 'D:\Github\Ingress-Field-Design\src\Tui\unified-portals-sample.txt'
.\build-fan\choose.exe --input $inputFile --layers 3 --start-id 0 --output '.\hcf-plan\fan-result.txt'
.\build-fan\baf-choose.exe --input $inputFile --group-a 0 --group-b 1 --start-id 0 --output '.\baf-plan\fan-result.txt'
.\build-fan\act.exe --input '.\hcf-plan\fan-result.txt' --start-id 2 --output '.\single-plan\fan-result.txt'
```

执行前创建上述报告的父目录。公开程序名称仍为 `baf-choose`、`choose`、`morekey`、`mult-choose`、`tri-choose`、`reswue`、`act`，Windows 加 `.exe`。
通用参数有 `--input`、`--output`、`--list-portals`、`--start-id`；模块参数有 `--layers`、`--group-a`、`--group-b`、`--more-keys`、`--solution` 和可选的 `--route`。
`--output` 决定报告及六个同目录文件的位置；后台任务历史默认存于 `planner-jobs`，可用 `--output-dir` 指定。
FanField 的 `fan-choose` 保留 `--anchor-id`，新增同样的 `--start-id` 和七文件输出。

```powershell
.\build-fan\field-tui.exe --module hcf --input $inputFile --start-id 0
.\build-fan\field-tui.exe --module single --input $inputFile --layers 3 --output-dir '.\plans' --run
.\build-fan\fan-tui.exe --input 'src\FanField\maxfield-ap-sample.txt' --anchor-id 0 --start-id 1 --view route
```

TUI 的 `--module` 可取 `fan`、`baf`、`hcf`、`morekeys`、`mult`、`tri`、`reswue`、`single`、`menu`。
`--snapshot FILE` 仅保存界面快照，不能与 `--run` 同用。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build
```

安装时保留完整目录：根目录有 `execution-worker`、`field-tui`、`LABEL`，各模块目录有公开入口和内部引擎。
测试会独立重放真实连线、场形成、钥匙库存和逐站距离，并验证全部公开入口、TUI、取消及格式往返。

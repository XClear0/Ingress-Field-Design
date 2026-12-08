# TUI 交互式规划界面

现已增加全部模块菜单。运行 `field-tui` 或不带参数的 `fan-tui`，用方向键 / 1–8 选择功能；工作区按 **F4 / M** 返回菜单。
BAF、HCF、MoreKeys、MultField、TriField、RESWUE 和单人行动表的设置与操作见[全功能 TUI 指南](../Tui/README.md)。下文介绍 FanField 工作区。

`fan-tui` 是单锚点扇形规划器的终端界面，支持 Windows 和 Linux，无需安装 Python 包、终端 UI 库或其他运行时依赖。

## 启动

在当前 Windows 工作区的 PowerShell 中运行：

```powershell
& 'D:\Github\Ingress-Field-Design\build-fan\fan-tui.exe'
```

也可以在启动时指定数据与输出目录：

```powershell
& 'D:\Github\Ingress-Field-Design\build-fan\fan-tui.exe' --input 'D:\IngressPlans\fan-001\maxfield-portals.txt' --output-dir 'D:\IngressPlans\fan-001\result'
```

程序先查找当前目录的 `maxfield-portals.txt`，再查找可执行文件旁的同名文件。
没有找到文件时进入空白工作区，按 F2 或 O 打开文件浏览器。
建议使用 Windows Terminal 或支持 ANSI 的 Linux 终端，至少 80 列 × 24 行，推荐 120 × 32。
界面可随终端窗口大小调整；尺寸不足时显示提示。

## 操作流程

1. 按 **F2 / O** 打开文件浏览器，用方向键选择文件或进入目录。支持 Maxfield Portal Exporter 的 TXT，以及 Bookmarks JSON。
2. 在左侧 Portal 列表中，用方向键或 J/K 移动光标。按 `/` 输入名称、ID 或坐标来筛选；中文可以直接输入。搜索后按 Enter 选择匹配的锚点，Esc 清除筛选。
3. 按 **Enter** 将当前高亮的 Portal 设为锚点，并生成预览。锚点行标记为 `A`；仅移动光标不会改变已经选择的锚点。
4. 右侧显示新增 Field、总 Field、新建与已有 Link、钥匙需求、补钥匙数量，以及 `AP 实际值 / 上限`。`OPTIMAL` 表示已证明最高 AP；`BEST FOUND` 表示当前最佳可执行值、尚未证明最优。按 **Tab** 切换字符地图、连线步骤、钥匙明细和步行路线。
5. 按 **F3 / D** 修改输出目录。路径框支持中文和空格，按 Ctrl+U 清空，Enter 应用，Esc 取消。输出目录在实际导出时创建。
6. 确认预览后按 **F6 / G** 导出七个文件。完成后底部显示 `EXPORTED 7 files` 和输出目录；将 `agent_assignments.txt` 或 CSV 复制到手机并导入 Link Overlay。
7. 按 **Q** 或 **Ctrl+C** 退出，程序恢复光标、颜色和终端输入模式。

导出统一七文件：报告、三个 Overlay 文件及 `walking-route.txt`、`walking-route.csv`、`walking-route.drawtools.json`，与命令行规划器相同。
按 S 将高亮 Portal 设为步行起点，X 恢复自由起点。路线先补齐缺钥匙，再执行连线，距离按球面直线估算，完整说明见[统一路线文档](../Tui/README.md#步行路线如何优化)。
输出目录默认是输入文件旁的 `fan-output`，也可通过参数或 F3 设置。再次导出会覆盖该目录内同名结果。
预览和浏览不会写规划文件。输入文件若在外部被修改，导出会停止并提示重新打开，以免使用过期预览；导出也会阻止汇总报告覆盖当前输入文件。

## 按键表

| 按键 | 功能 |
| --- | --- |
| F2 / O | 浏览并打开输入文件 |
| 方向键 / J / K | 移动 Portal 列表光标 |
| Home / End / PgUp / PgDn | 首尾定位与翻页 |
| `/` | 筛选 Portal 名称、ID、坐标 |
| Enter | 选择当前锚点并预览 |
| F5 / R | 重新计算预览 |
| S / X | 高亮点设为步行起点 / 自由起点 |
| Tab | 切换地图、连线步骤、钥匙明细 |
| `[` / `]` | 翻看连线或钥匙明细的前后页 |
| F3 / D | 设置输出目录 |
| F6 / G | 导出七个结果文件 |
| F1 / H / `?` | 显示帮助 |
| Esc | 关闭对话框或清除筛选 |
| Ctrl+U | 清空路径或搜索内容 |
| Q / Ctrl+C | 退出 |

文件浏览器中，Enter 打开文件或目录，Backspace 返回上一级，P 切换到手动输入路径。
路径框中的普通字母不会触发全局快捷键。

## 地图与已有连线

地图中的 `A` 是锚点，`o` 是其他 Portal；`.` 是新建线，`:` 是保留的已有线。
图形按锚点中心投影绘制，数字是输入的 Portal ID。点很多时只绘制点，避免数字挤在一起。
这是字符示意图，正式行动前仍需在 IITC 检查实际阻挡与现场条件。

全部输入 Portal 都必须与所选锚点直接连接，程序以新增连线和成场 AP 最高为目标补充外围线；支持内层场与外围闭环。不会自动筛除同方向点，必选线重叠或交叉时会报错。
底层检查 `EXISTING_LINK` 兼容性、2000 米场内出链限制与 SBUL 出链容量，库存不足会列出待补数量。AP 不包含占领、部署或活动倍率，详见 [算法说明](README.md#算法)。
无法形成规划时，底部显示错误，右侧显示原因；可以选择其他锚点或重新打开调整后的文件。

## 编译与检查

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target FanField FanFieldTUI
```

CMake 安装和发布包会同时包含 `fan-choose`、`fan-tui`、样例和说明。
TUI 与命令行通过同一个 `FanFieldCore` 调用算法，没有独立的规划实现。

构建完整测试目标后，可使用 CTest 或直接运行测试：

```bash
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
python tests/test_tui.py build/fan-tui build/fan-choose build/FanFieldTUIActionsTest
```

Windows 的可执行文件扩展名为 `.exe`；Visual Studio 多配置构建通常放在 `build/Release/`。
测试覆盖四种结果视图、筛选、中文名称与路径、窗口尺寸、输入错误、键盘动作、文件浏览、预览不写盘和导出防护。

用于诊断布局时，可以生成不进入交互模式的纯文本快照：

```bash
fan-tui --input maxfield-portals.txt --anchor-id 0 --snapshot screen.txt --width 120 --height 32 --view map
```

快照只写指定的屏幕文件，不导出规划；`--view` 也可使用 `links` 或 `keys`。

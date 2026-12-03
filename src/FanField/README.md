# 单锚点扇形规划 FanField

直接读取 [Maxfield Portal Exporter](https://github.com/XClear0/Maxfield-Portal-Exporter)
下载的 `maxfield-portals.txt`，指定一个锚点，生成所有三角形共用该点的开放扇形。
输出的 TXT 和 CSV 可直接导入
[Maxfield Link Overlay](https://github.com/XClear0/Maxfield-Link-Overlay)。

可运行 `fan-tui`（Windows 为 `fan-tui.exe`）通过文件浏览、搜索和方向键
选择锚点，查看字符地图、连线顺序及钥匙需求，再按 F6 导出。详见
[TUI 操作说明](TUI.md)。命令行与 TUI 使用同一规划核心。

m 个不同方向的外围点对应 m−1 个扇形三角形、2m−1 条总连线。
已有的兼容连线会保留，行动清单只列出还需要建立的线。

## Windows 完整使用流程

### 1. 在 IITC 导出候选点

1. 启用 IITC-CE、Draw Tools 和 Maxfield Portal Exporter。
2. 用 Draw Tools 多边形或圆形圈定外围候选区域；如果锚点在区域外，可以额外放置 Marker，并选择“顶点 + 区域（合并）”。
3. 移动、缩放地图，等待需要的 Portal 和真实 Intel Link 加载。
4. 打开 `Toolbox → Maxfield Export`，选择相应的导出范围。
5. 按需启用“包含已有 Key 数量”和“导出所选 Portal 间已加载的己方 Intel Link”。Bookmarks 包含规则会加入全部收藏，应确认它们都属于本次规划。
6. 点击“重新生成”，检查未匹配顶点与导出数量，然后下载 `maxfield-portals.txt`。

至少需要一个锚点、两个不同方向的外围点。输入文件直接使用下载内容，支持 UTF-8 BOM，无需改写为 JSON，也不需要查找 GUID。

### 2. 保存文件并列出编号

每份规划使用独立目录，例如先在 PowerShell 执行：

```powershell
$planner = 'D:\Github\Ingress-Field-Design\build-fan\fan-choose.exe'
$planDir = 'D:\IngressPlans\fan-001'
New-Item -ItemType Directory -Force -Path $planDir | Out-Null
```

把下载文件保存为 `D:\IngressPlans\fan-001\maxfield-portals.txt`，然后执行：

```powershell
& $planner --input "$planDir\maxfield-portals.txt" --list-portals
```

输出为 ID、名称、坐标、已有 Key 数量、SBUL 标记。找到固定锚点对应的 ID。
ID 从 **0** 开始，按文件中 Portal 记录的顺序分配；空行、注释和 `EXISTING_LINK` 指令不占用 ID。
`--list-portals` 只列出数据，不生成或覆盖规划。

### 3. 按编号固定锚点

假设锚点 ID 为 0：

```powershell
& $planner --input "$planDir\maxfield-portals.txt" --anchor-id 0 --output "$planDir\fan-result.txt"
if ($LASTEXITCODE -ne 0) { throw '规划失败，请先处理上方错误信息。' }
```

锚点不在第一行时，将 `0` 改为列表中的实际 ID。
输出目录须事先存在。每次成功运行会覆盖同目录的四个输出文件：

| 文件 | 用途 |
| --- | --- |
| `fan-result.txt` | 连线图、详细步骤、编号对应关系、库存与补钥匙数量 |
| `agent_assignments.txt` | 可直接导入 Link Overlay 的行动总表 |
| `agent_1_assignment.txt` | 同一份单人任务的个人行动清单 |
| `agent_assignments.csv` | 同一行动清单的六列 CSV 版本 |

省略 `--input` 时读取当前工作目录的 `maxfield-portals.txt`。
文本输入必须显式指定 `--anchor-id`；省略时会提示先使用 `--list-portals`。
`--output` 是汇总报告路径，不能使用上述三个行动清单的保留文件名。

### 4. 检查图形与钥匙

打开 `fan-result.txt`，将 `DrawTools JSON:` 下一行的完整 JSON 数组导入 IITC Draw Tools。
蓝色表示新建连线，橙色表示保留的已有连线。标题和整个汇总报告不属于可直接导入的 JSON。

`Plan JSON` 的 `portals` 中，每条记录包含：

- `number`、`inputId`：文本输入时均为原文件的 Portal ID；锚点不会被重新编号为 0。
- `name`、`latlng`：名称与经纬度。
- `selected`：是否被选入当前扇形。
- `keysAvailable`：输入文件中的库存；未提供时按 0 计算。
- `keysProvided`：是否明确提供过库存列。
- `keysRequired`：这份新建行动清单需要的钥匙数，已有线不再消耗钥匙。
- `keysToFarm`：`max(0, keysRequired - keysAvailable)`，即还需补多少把。
- `sbul`：输入中的 SBUL 标记。

库存不足会列出补钥匙数量，仍允许生成规划。已有库存是文件导出时的快照。

Exporter 文本包含名称、URL 和可选库存，没有真实 Portal GUID。因此文本输入的 `Bookmarks JSON` 目录为空，`bookmarksAvailable` 为 false；地图预览请使用 DrawTools。
`portals.guid` 和 `anchorGuid` 为 null。内部关联使用 `portals.ref`、`anchorRef`，`steps`、`fields`、`portalOrder`、`keyRequirements` 通过这些引用对应记录。

### 5. 导入 Android 执行

把 `agent_assignments.txt` 或 `agent_assignments.csv` 的实际文件复制到手机，任选一种即可。
`agent_1_assignment.txt` 包含同样的单人任务，也可以导入。

1. 打开 Maxfield Link Overlay，在“选择规划”的导入入口选择文件。
2. 检查导入 Link 总数，应等于生成器显示的 `Links`，所有 Agent 为 1。
3. 授予“显示在其他应用上层”权限；Android 13 及以上允许通知。
4. 点击“在游戏上方显示”，再打开 Ingress。
5. 每完成一条连线点击“下一条”；起点变化时浮窗变色是正常提示。

浮窗的后续 Key 数表示“后面的 Link 还会有多少次指向当前起点”；按整份规划备钥匙请查看 `keysRequired` 和 `keysToFarm`。

导入格式依据上游 [PlanParser.java](https://github.com/XClear0/Maxfield-Link-Overlay/blob/main/app/src/main/java/io/github/xclear0/maxfieldoverlay/PlanParser.java) 核对，并直接调用实际解析器验证。

## 输入格式

按 [Exporter 的输出说明](https://github.com/XClear0/Maxfield-Portal-Exporter#输出格式)，支持以下形式：

```text
# ID 0（注释行自身不占 ID）
固定锚点; https://intel.ingress.com/intel?ll=39.900000,116.390000&z=17&pll=39.900000,116.390000; 2; SBUL
外围点一; https://intel.ingress.com/intel?ll=39.902000,116.388000&z=17&pll=39.902000,116.388000; 1
外围点二; https://intel.ingress.com/intel?ll=39.903000,116.390000&z=17&pll=39.903000,116.390000

EXISTING_LINK; 1; 0
```

- 名称与属性以英文分号分隔。
- 坐标读取 Intel URL 的 `pll=纬度,经度`，不使用地图视角的 `ll`。
- 已有 Key 数量可省略，必须是非负整数；SBUL 可选。
- 支持空行、`#` 整行或行末注释，以及 UTF-8 BOM、LF 和 CRLF。
- 支持 URL 中经过百分号编码的坐标分隔符。
- 坐标必须有效；同坐标重复记录、重复 URL/库存属性、未知属性会报出行号，避免发生编号歧义。

### 已有连线的处理

`EXISTING_LINK; 起点ID; 终点ID` 按真实方向保留，不能改成尚未建立的规划线。

- 兼容的已有径向边和外围边会显示在图中，但不再列入新建步骤，不重复计算钥匙。
- 算法会选择没有被已有外围边占用的断口，尽量保留这些边。
- 若已有边连接非相邻外围点、涉及被排除的同方向点，或外围已形成完整闭环，则不符合当前开放扇面，会明确报错。
- 不会静默丢弃上述约束；请调整候选点或锚点，使目标扇形与需要保留的真实现状相容。
- 已有三角形记录在 `existingFieldCount`，预计新增三角形记录在 `newFieldCount`，`fieldCount` 是最终扇形的总三角形数。
- `linkCount` 仅统计新建行动，`existingLinkCount` 统计保留线；`existingLinks` 保存它们原来的方向。
- `steps.closesField` 和 `steps.fieldCount` 按每一步实际补齐的扇形三角形计算，已有外围边也可能让径向边成为最后一条成场线。
- 若全部目标连线已经存在，则报错提示没有新的行动清单，避免生成 Overlay 无法导入的空任务。

出链容量沿用 Maxfield 的约定：普通点 8 条，`SBUL` 标记表示按两枚 SBUL 配置为 24 条；已有出链也计入容量。标记来自输入文件，不代表程序确认了实际装备。

当前模块生成几何扇形与单人连线顺序，实地阵营、阻挡、场下出链规则、距离和装备、可达性仍需结合现状核实。它不自动改变已有方向或另做通用多重场续建规划。

## 算法

1. 将经纬度转换为球面坐标，以锚点的正北为 0°，顺时针计算方位角。
2. 排除与锚点重合的点。同方向（容差 1e-10 弧度）只保留最近的点，距离相同时按内部引用确定，保证结果可复现。
3. 按方位角排序，在允许的循环角度空隙中选择最大的断口，避开需要保留的已有外围边。
4. 连接锚点到所有外围点，以及相邻外围点；不闭合首尾。
5. 保留已有边，按外围点顺序输出还未建立的连线，并计算真实的成场步骤和新建钥匙需求。

m 个有效方向下，开放扇面最多有 m−1 个三角形。无已有约束时，最大空隙断口使角度跨度最小；跨度可以超过 180°，但每对相邻径向边的夹角必须严格小于 180°，各扇形三角形互不重叠。

在锚点的开半球内，大圆短弧通过锚点中心投影映射为直线，所以上述方位角顺序保证连线不交叉。每个候选点到锚点的球心夹角须小于 90°，最多 1000 个 Portal；少于两个有效方向或无法形成有效三角形时报错。核心排序与合法扇面生成的时间复杂度 O(n log n)，有效扇形下空间 O(n)。

没有已有连线时，外围点 P1…Pm 的步骤为：

```text
P1 → A
P2 → A，P2 → P1
P3 → A，P3 → P2
……
Pm → A，Pm → P(m−1)
```

需要 m 把锚点钥匙，以及 P1 到 P(m−1) 各一把钥匙。有已有边时，行动表会跳过它们，实际库存与需求以报告为准。

## Bookmarks JSON 兼容模式

已有 JSON 文件仍可使用，按内容自动识别：

```powershell
& $planner --input 'D:\IngressPlans\old-plan\portal.txt' --anchor '真实锚点GUID' --output 'D:\IngressPlans\old-plan\fan-result.txt'
```

也可以使用 `--anchor-id`，先用 `--list-portals` 查看该输入的内部编号。不要同时传入两种锚点参数。
未指定锚点时，JSON 的 `portals.idA.bkmrk` 必须恰好有一条记录。
JSON 会读取全部文件夹，按真实 GUID 去重；这类输入能够输出有效的选点书签。

兼容模式的行动表仍按锚点 0、外围点 1…m 编号，`inputId` 保留读取时的编号；文本模式的行动表始终保留原导出编号。

## 结果文件格式

汇总报告保持三个区段：`Bookmarks JSON:`、`DrawTools JSON:`、`Plan JSON:`，每个标题的下一行是完整 JSON。

TXT 行动表每条 Link 占两条数据行：

```text
Link ; Agent ;   # ; Link Origin
                 # ; Link Destination

   1 ;     1 ;   1 ; North west
             ;   0 : Anchor
```

CSV 列顺序为：

```csv
LinkNum,Agent,OriginNum,OriginName,DestinationNum,DestinationName
1,1,1,"North west",0,"Anchor"
```

Link 编号从 1 连续递增，Agent 固定为 1。名称中的逗号和引号按 CSV 规则处理，换行等分隔符归为空格；原始名称仍保留在具有真实 GUID 的书签中。

应用限制为 10000 条 Link、5000000 个 Java 字符。生成器最多 1000 个 Portal，对应最多 1997 条新 Link，并对行动清单采用更保守的 5000000 字节上限。

## 编译、样例与验证

CMake 会构建和安装 FanField；源码为 ASCII，数据和说明为 UTF-8，无需转换为 GBK。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target FanField
```

当前 Windows 工作区已编译的程序可直接运行：

```powershell
$repo = 'D:\Github\Ingress-Field-Design'
New-Item -ItemType Directory -Force -Path "$repo\build-fan\demo-exporter" | Out-Null
& "$repo\build-fan\fan-choose.exe" --input "$repo\src\FanField\maxfield-portals-sample.txt" --list-portals
& "$repo\build-fan\fan-choose.exe" --input "$repo\src\FanField\maxfield-portals-sample.txt" --anchor-id 0 --output "$repo\build-fan\demo-exporter\fan-result.txt"
```

普通样例应输出 3 个 Field、7 条新 Link；`maxfield-retained-sample.txt` 包含三条已有线，应输出 1 个已有 Field、2 个新增 Field、4 条新 Link。示例点仅用于演示格式。

常规测试只依赖 Python 3 标准库，CMake 找到 Python 时也会注册 CTest：

```bash
python tests/test_fanfield.py build-fan/fan-choose.exe
ctest --test-dir build -C Release --output-on-failure
```

真实导出插件的契约测试（需要 Node.js 和 Exporter 仓库，只读加载其实际源码）：

```powershell
node tests/test_exporter_compatibility.js build-fan/fan-choose.exe D:/Github/Maxfield-Portal-Exporter/iitc-maxfield-portal-exporter.user.js
```

真实 Overlay 解析器与钥匙统计测试（需要 JDK、Overlay 仓库和 org.json JAR）：

```powershell
python tests/test_overlay_compatibility.py build-fan/fan-choose.exe --overlay-repo D:/Github/app --json-jar '填写本机org.json依赖JAR的路径'
```

两种外部测试均不会修改相应仓库。覆盖 BOM、库存、已有连线、中文和特殊名称，以及 1000 个 Portal / 1997 条 Link 的规模。

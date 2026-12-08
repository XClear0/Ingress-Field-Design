# 单锚点扇形规划 FanField

直接读取 [Maxfield Portal Exporter](https://github.com/XClear0/Maxfield-Portal-Exporter)
下载的 `maxfield-portals.txt`，指定一个锚点，要求**其余全部 Portal 都与这个锚点直接连接**，以新增连线、成场的基础 AP 最高为目标生成行动顺序。
输出的 TXT 和 CSV 可直接导入
[Maxfield Link Overlay](https://github.com/XClear0/Maxfield-Link-Overlay)。

可运行 `fan-tui`（Windows 为 `fan-tui.exe`）通过文件浏览、搜索和方向键
选择锚点，查看字符地图、连线顺序及钥匙需求，再按 F6 导出。详见
[TUI 操作说明](TUI.md)。命令行与 TUI 使用同一规划核心。

程序会补充合法的外围连线，可以闭合外围、形成内层场；最终场不必全部共用锚点。
不会为提高分数删除输入点。已有的兼容连线会保留，行动清单只列出还需要建立的线。
AP 按 `313 × 新建 Link 数 + 1250 × 新增 Field 数` 计算，不包含占领、部署、活动倍率或已有线场的 AP。

## Windows 完整使用流程

### 1. 在 IITC 导出候选点

1. 启用 IITC-CE、Draw Tools 和 Maxfield Portal Exporter。
2. 用 Draw Tools 多边形或圆形圈定外围候选区域；如果锚点在区域外，可以额外放置 Marker，并选择“顶点 + 区域（合并）”。
3. 移动、缩放地图，等待需要的 Portal 和真实 Intel Link 加载。
4. 打开 `Toolbox → Maxfield Export`，选择相应的导出范围。
5. 按需启用“包含已有 Key 数量”和“导出所选 Portal 间已加载的己方 Intel Link”。Bookmarks 包含规则会加入全部收藏，应确认它们都属于本次规划。
6. 点击“重新生成”，检查未匹配顶点与导出数量，然后下载 `maxfield-portals.txt`。

至少需要一个锚点和另一个点；两个点也可以生成只有连线、没有场的规划。输入文件直接使用下载内容，支持 UTF-8 BOM，无需改写为 JSON，也不需要查找 GUID。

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
输出目录须事先存在。每次成功运行会覆盖同目录的七个输出文件：

| 文件 | 用途 |
| --- | --- |
| `fan-result.txt` | 连线图、详细步骤、编号对应关系、库存与补钥匙数量 |
| `agent_assignments.txt` | 可直接导入 Link Overlay 的行动总表 |
| `agent_1_assignment.txt` | 同一份单人任务的个人行动清单 |
| `agent_assignments.csv` | 同一行动清单的六列 CSV 版本 |
| `walking-route.txt` | 按访问次序列出补钥匙与连线任务 |
| `walking-route.csv` | 访问编号、Portal、补钥匙、Link 步骤和距离 |
| `walking-route.drawtools.json` | 绿色步行示意折线，可导入 IITC |

省略 `--input` 时读取当前工作目录的 `maxfield-portals.txt`。
文本输入必须显式指定 `--anchor-id`；省略时会提示先使用 `--list-portals`。
`--output` 是汇总报告路径，不能使用上述三个行动清单的保留文件名。

### 4. 检查图形与钥匙

打开 `fan-result.txt`，将 `DrawTools JSON:` 下一行的完整 JSON 数组导入 IITC Draw Tools。
蓝色表示新建连线，橙色表示保留的已有连线。标题和整个汇总报告不属于可直接导入的 JSON。

命令行会输出 `AP: 实际值 / upper bound 上限`。TUI 摘要也显示相同的 AP：

- `OPTIMAL` / `proven optimal`：行动顺序可执行，且 AP 达到计算出的上限，已证明是该锚点与输入约束下的最高 AP。
- `BEST FOUND`：当前搜索得到的可执行最高值，尚未证明全局最优；不要将上限当成实际可获得 AP。

报告中对应 `ap`、`apUpperBound`、`apGap`、`optimal`、`optimizationStatus`。
`steps.ap` 是每一步的基础 AP。`allPortalsConnectedToAnchor` 为 true，`mandatoryAnchorLinkCount` 为全部非锚点数量；已有径向边也满足这一连接要求。

`Plan JSON` 的 `portals` 中，每条记录包含：

- `number`、`inputId`：文本输入时均为原文件的 Portal ID；锚点不会被重新编号为 0。
- `name`、`latlng`：名称与经纬度。
- `selected`：成功的规划中全部为 true；不会自动删点。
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
- 已有外围闭环和非相邻外围连线可以保留，只要不与必建的锚点连线或其他已有线相交，也不穿过其他 Portal。
- 若输入点与锚点重合、多个点处于锚点同一射线上而必选线重叠，或已有线阻断必选线，明确报错；不会静默删点或忽略已有线。
- `existingFieldCount` 按已有边组成的非退化三角形估计，`newFieldCount` 按每一步实际成场规则计算，`fieldCount` 是两者之和。Exporter 没有真实 Field 数据，无法判断已有三角形是否曾形成空场；有此情况须先核对现场。
- `linkCount` 仅统计新建行动，`existingLinkCount` 统计保留线；`existingLinks` 保存它们原来的方向。
- `steps.closesField` 和 `steps.fieldCount` 按实际闭合时机计算：一条 Link 每侧最多生成一个 Field，同侧存在多个三角形时只计面积最大的一个；不会把所有闭合三角形都加分。
- 若全部目标连线已经存在，则报错提示没有新的行动清单，避免生成 Overlay 无法导入的空任务。

出链容量沿用 Maxfield 的约定：普通点 8 条，`SBUL` 标记表示按两枚 SBUL 配置为 24 条；已有出链也计入容量。标记来自输入文件，不代表程序确认了实际装备。

程序会检查已知场覆盖：从场内出链只允许距离严格小于 2000 米；对新线统一分配方向，优先外围指向锚点，并满足出链容量。已有方向保持不变。库存不参与 AP 优化，缺少的钥匙会列为待补；随后在保留成场结果和 AP 的前提下优化补钥匙与执行路线，详见[统一路线说明](../Tui/README.md#步行路线如何优化)。
导出数据之外的阻挡、场、阵营、Portal 等级与实际装备、可达性仍需结合现场核实。

## 算法

1. 用锚点中心的球面投影将大圆短弧映射为直线，按方位角排序，保留全部输入点，验证必选径向边及已有线的兼容性。
2. 扫描所有径向方向，找出不会穿过必选线或 Portal 的外围候选边，以不同顺序补全不交叉的三角剖分。
3. 从完整图逆序拆边，再反转为建线顺序，优先避免同侧多个三角形同时闭合而损失 Field。每个候选顺序都从已有边和场开始逐步重放。
4. 逐步选择每侧实际生成的最大场，检查场内出链距离，并以容量匹配分配新线方向。不能执行的可选外围线可以舍弃，必选锚点连线不能舍弃。
5. 比较新建连线与成场 AP，保留最高值；达到可证明上限时提前完成。根据规模最多搜索 12 种剖分、每种 10 种顺序，并保留全径向边的基础方案。搜索未达到上限时报告 `best_found`，此时是启发式结果，不保证全局最优；未找到可执行的全点方案则报错，不表示已经穷举证明无解。

上限的依据是：在含全部径向边的平面图中，设 n 为总点数、h 为凸包边界上的点数（包括边界共线点），非共线情况下总边数至多 `3n−h−3`。
总三角形数在锚点位于边界时至多 `3n−2h−2`；在内部时至多 `3n−2h−3`，若凸包恰好有 3 个点则再加 1。
非锚点三角形除三角形凸包外，内部不能包含其他点，否则其必选径向线会穿过三角形边。
减去已有边、已有三角形及必选线闭合时不可避免的空场损失后，可得到新增 AP 的上限；`optimal=true` 仅在重放得到的 AP 等于这个上限时成立。

例如 [maxfield-ap-sample.txt](maxfield-ap-sample.txt) 中，锚点与两个外围点组成外三角形，另有一个内层点。
原先相邻扇形只能建 5 条线、2 个场（4065 AP）；新方案建 6 条线、4 个场（6878 AP），全部点仍与同一锚点连接，达到上限。

每个点到锚点的球心夹角须小于 90°，最多 1000 个 Portal。径向同方向容差为 1e-10 弧度，投影几何判断使用归一化坐标容差。
候选边扫描和邻接矩阵空间为 O(n²)，剖分与顺序搜索最坏为 O(n³)；大规模输入会减少搜索次数。
`portalOrder` 只是按方位角排列的非锚点引用；步行顺序见 `walkingRoute.visits`，执行顺序、方向、库存与需求以 `steps` 和行动清单为准。

新增 `--start-id N` 可固定步行起点，省略则自由选择；起点与锚点可以不同。路线先补齐缺钥匙，再执行连线，距离按球面直线估算。路径优化是启发式，不保证全局最短；`optimal` 仍只表示 AP 证明。统一 Plan JSON 和汇总报告也可以作为 Portal 输入，保留编号、库存、SBUL 与已有线。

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

应用限制为 10000 条 Link、5000000 个 Java 字符。生成器最多 1000 个 Portal，平面图上限为 2994 条总 Link；新建数还需减去已有线。行动清单采用更保守的 5000000 字节上限。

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

普通样例输出 3 个 Field、7 条新 Link、5941 AP；`maxfield-retained-sample.txt` 包含三条已有线，输出 1 个已有 Field、2 个新增 Field、4 条新 Link、3752 新增 AP；`maxfield-ap-sample.txt` 输出 4 个 Field、6 条新 Link、6878 AP。三个样例均达到上限。示例点仅用于演示格式。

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

两种外部测试均不会修改相应仓库。覆盖 BOM、库存、已有连线、中文和特殊名称、内层场，以及 1000 个 Portal / 1998 条 Link 的环形规模。核心测试另会穷举小型点集的合法连线图，核对最高 AP，并独立重放成场、容量与场内出链约束。

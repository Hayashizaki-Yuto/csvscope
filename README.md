# csvscope

[![CI](https://github.com/Hayashizaki-Yuto/csvscope/actions/workflows/ci.yml/badge.svg)](https://github.com/Hayashizaki-Yuto/csvscope/actions/workflows/ci.yml)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C)
![CMake](https://img.shields.io/badge/CMake-3.16%2B-064F8C)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

一个零依赖、面向命令行的 **C++17 CSV 数据画像工具**。

`csvscope` 会读取一份 CSV，自动推断每一列的类型，并汇总缺失情况、唯一值数量、数值统计和高频取值。它适合在写数据分析脚本之前快速了解一份陌生的数据，也适合在数据交付、问题排查或 CI 中生成可复现的 Markdown / JSON 报告。

![csvscope 终端运行效果](docs/demo.png)

## 功能

- **自动类型推断**：`integer`、`float`、`boolean`、`text`、`empty`
- **数据质量概览**：非空数量、缺失数量与占比、唯一值数量
- **数值统计**：最小值、中位数、均值、最大值、总体标准差
- **高频取值**：按出现次数降序、值字典序升序稳定排序
- **规范 CSV 解析**：引号字段、转义引号、字段内换行、自定义分隔符、CRLF / LF / 裸 CR、UTF-8 BOM
- **三种输出**：终端对齐表格、GitHub Markdown 表格、便于程序处理的 JSON
- **UTF-8 友好**：中文列名的显示宽度对齐、按字符安全截断、JSON 正确转义
- **工程化**：无第三方运行时依赖，CMake 构建，单元测试与 CLI 冒烟测试，Windows / Linux GitHub Actions CI

## 快速开始

### 环境要求

- CMake 3.16+
- 支持 C++17 的编译器（需支持浮点 `std::from_chars`；CI 使用 Ubuntu、Windows 的最新托管镜像）

### 构建与测试

```bash
git clone https://github.com/Hayashizaki-Yuto/csvscope.git
cd csvscope
```

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

单配置生成器（如 Ninja、Unix Makefiles）下，产物通常在 `build/csvscope`（Windows 为 `build\csvscope.exe`）；Visual Studio 多配置生成器下，产物通常在 `build\Release\csvscope.exe`。

### 运行

```bash
./build/csvscope samples/sales.csv

# Windows + Visual Studio 生成器
.\build\Release\csvscope.exe samples\sales.csv
```

也可以直接使用仓库自带的示例数据：

```bash
csvscope samples/sales.csv
```

## 使用说明

```text
csvscope [options] <file>
csvscope [options] -            # 从标准输入读取
```

| 选项 | 说明 |
| --- | --- |
| `-d, --delimiter <char>` | 字段分隔符，默认 `,`；支持单个字符，以及 `\t`、`tab`、`comma`、`semicolon`、`pipe` |
| `-f, --format <name>` | 输出格式：`table`（默认）、`markdown`、`json`；`md` 是 `markdown` 的别名 |
| `-n, --max-values <n>` | 每列保留的高频值数量，范围 0–1000，默认 3；设为 0 时不保留高频值 |
| `--no-header` | 第一行不是表头，所有列命名为 `column_1`、`column_2`… |
| `-h, --help` | 显示帮助 |
| `--version` | 显示版本 |

### 示例

```bash
# 默认终端表格
csvscope samples/sales.csv

# 生成 JSON，保留每列前 5 个高频值
csvscope --format json --max-values 5 samples/sales.csv > profile.json

# 生成可直接放进 GitHub Issue / PR 的 Markdown 报告
csvscope --format markdown samples/sales.csv > report.md

# 无表头、分号分隔的 CSV
csvscope --delimiter ';' --no-header data.csv

# 从标准输入读取
cat data.csv | csvscope --format json -
```

PowerShell 下从标准输入读取示例：

```powershell
Get-Content data.csv | .\build\csvscope.exe --format json -
```

### 输出格式

- `table`：面向终端的对齐表格，适合快速浏览。
- `markdown`：带标题和统计表的 Markdown 文档，可直接粘贴到 README、Issue 或 PR。
- `json`：字段顺序固定的 JSON 文档，适合进一步处理。例如：

```json
{
  "source": "samples/sales.csv",
  "rows": 20,
  "columns": [
    {
      "name": "region",
      "type": "text",
      "non_missing": 19,
      "missing": 1,
      "missing_percent": 5,
      "unique": 4,
      "top_values": [
        {"value": "East", "count": 5},
        {"value": "North", "count": 5},
        {"value": "South", "count": 5}
      ]
    }
  ]
}
```

`integer` 和 `float` 列会额外包含 `min`、`max`、`mean`、`median`、`stddev`；整数列的 `min` / `max` 使用精确整数输出。`top_values` 始终存在，项数由 `--max-values` 控制。

## 统计口径与 CSV 规则

- **表头**：默认第一行是表头；会去除表头两侧的 ASCII 空白。空表头命名为 `column_N`；重复表头依次追加 `_2`、`_3` 等后缀并保证唯一。使用 `--no-header` 时，列名统一为 `column_1`、`column_2`…
- **缺失值**：空字段，或去除两侧 ASCII 空白后为空的字段。判断类型和解析数字时忽略两侧空白；唯一值和高频值默认保留原始文本（布尔值除外）。
- **类型推断优先级**：`integer` → `float` → `boolean` → `text`。整列非缺失值均可由 `int64` 完整表示时判为 `integer`；否则若能解析为有限 `double`（支持科学计数法）则判为 `float`；否则若全为不区分大小写的 `true` / `false` 则判为 `boolean`；其余为 `text`。全部缺失时判为 `empty`。`nan`、`inf` 等非有限值不会被当作数字。
- **数值统计**：只对非缺失且能解析为数字的值计算。`stddev` 为**总体标准差**（除以 N）；偶数个值的中位数取中间两项的平均值。整数溢出但能表示为有限浮点数的列会归为 `float`。
- **唯一值**：非缺失值中的不同文本数量。布尔列按归一化后的 `true` / `false` 计数；其他类型按原始文本精确计数。
- **高频值**：按出现次数从高到低排序；次数相同时按值升序排列，再取前 `--max-values` 项，因此输出是确定的。终端表格中数值列展示数值统计，布尔列和文本列展示高频值。
- **CSV 引号**：支持形如 `"a,b"` 的字段；字段内的双引号写作 `""`；引号字段内可以包含分隔符和换行（CRLF / LF / 裸 CR 在引号字段内统一为 `\n`）。闭合引号之后只允许分隔符、换行或文件结束；不支持“引号后加空格”的非严格写法。
- **空行与列数**：记录之间的完全空行会被跳过；仅由分隔符组成的行（如 `,,`）是包含三个空字段的有效记录。数据行的字段数必须与表头一致。
- **错误处理**：CSV 语法或列数错误会带行号输出到标准错误，退出码为 1；命令行参数、未知格式或无法打开文件时退出码为 2。
- **输入编码**：程序不做字符集转码，建议输入使用 UTF-8；数字解析固定使用 `.` 作为小数点，不依赖系统区域设置。

## 工程设计

```text
.
├── CMakeLists.txt
├── include/csvscope/
│   ├── csv.hpp          # CSV 读取器与错误类型
│   ├── profiler.hpp     # 列画像的数据结构与 Profiler
│   ├── report.hpp       # table / markdown / json 渲染器
│   └── version.hpp
├── src/
│   ├── csv.cpp          # 增量状态机解析 CSV
│   ├── profiler.cpp     # 类型推断、Welford 统计、频次统计
│   ├── report.cpp       # 表格对齐、UTF-8 宽度、转义与渲染
│   └── main.cpp         # 命令行参数与标准输入 / 文件入口
├── tests/test_csvscope.cpp
├── samples/sales.csv
├── docs/demo.png
└── .github/workflows/ci.yml
```

- **解析与统计分离**：`CsvReader` 每次只读一条记录，底层只依赖 `std::istream`，因此文件、标准输入和测试中的 `std::stringstream` 共用同一套逻辑。
- **单遍统计**：`Profiler` 在扫描过程中维护类型候选、频次表、边界和 Welford 在线均值 / 方差；中位数只对数值列保存一份值用于排序。
- **渲染器无副作用**：`render_table`、`render_markdown`、`render_json` 都是接收 `Profile` 的纯函数，便于单独测试与复用。
- **关注细节**：错误信息带行号；表格考虑 UTF-8 显示宽度；JSON 转义控制字符；高频值并列时输出顺序稳定。

## 测试

测试覆盖：

- CSV 引号、转义、字段内换行、BOM、CRLF / LF / 裸 CR、空行和空字段
- 带行号的错误：未闭合引号、非法引号、闭合引号后的非法字符、列数不一致、空输入
- 类型推断、缺失值、整数溢出、科学计数法、非有限值、边界值
- 均值、中位数、总体标准差、频次和并列排序
- 自定义分隔符与 `--no-header`
- 表头归一化
- JSON 转义、Markdown 转义、UTF-8 列名与显示对齐

运行：

```bash
ctest --test-dir build -C Release --output-on-failure
```

CI 会在 Ubuntu、Windows 两个平台执行配置、构建和全部测试，配置见 [.github/workflows/ci.yml](.github/workflows/ci.yml)。代码只依赖 C++17 标准库与 CMake，macOS 上也可使用 Clang 按相同命令构建；由于 GitHub 托管 macOS runner 的排队时间不稳定，暂未纳入默认矩阵。

## 当前边界

- 一次分析一个 CSV；在扫描结束前不会输出部分结果。中位数需要保留数值列的数据，因此不面向远超内存规模的数据集。
- 没有日期、时间、货币、IP 等语义类型推断；它们会显示为 `text`。
- 这是一个分析工具，不是 CSV 清洗或转换工具，不会修改输入文件。

## License

[MIT](LICENSE)

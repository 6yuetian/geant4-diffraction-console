# 200 kV 单晶金薄膜电子衍射

Windows 控制台与编译步骤见[仓库首页](../README.md)。

这是一个可独立编译运行的 Geant4 工程。200 kV 加速电压对应 200 keV 单能电子。程序计算单晶膜的衍射束及其强度，再用 Geant4 跟踪采样得到的电子并记录平面探测器命中。

| 部件 | 默认设置 |
|---|---|
| 电子源 | `z = −5 mm`，沿实验室 `+z` 准直入射，发射位置在直径 10 μm 的圆盘内均匀采样 |
| 单晶金膜 | 居中放在 `z = 0`，厚 5 nm，宽 2 × 2 mm²，FCC 晶格常数 4.0782 Å，法线沿 Au [001] |
| 探测面 | `z = 500 mm`，垂直于束轴，有效面积 80 × 80 mm²，记录电子的首次入射状态 |

支持 `--zone-axis 001|110|111`。零倾角时，这个方向是膜法线和入射方向。此时实验室 `+x` 在 [001]、[110]、[111] 三种设置下分别沿晶体 [100]、[001]、[1 −1 0]。改变 `--tilt-x-mrad` 或 `--tilt-y-mrad` 时，金膜与晶格一起绕固定的实验室轴旋转，先绕 X，再绕 Y。电子源与探测面固定。

## 编译和运行

在项目目录中运行。工程使用本机 Geant4 11.0.3 验证。

```bash
source /opt/geant4/geant4-install/bin/geant4.sh
cmake -S . -B build -DGeant4_DIR=/opt/geant4/geant4-install/lib/Geant4-11.0.3 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/au_single_crystal_diffraction --events 100000
```

默认写入 当前工作目录下的 `au_single_crystal_hits.dat`。每次正常结束后替换同名文件。可通过 `--output` 指定新文件名。

```bash
./build/au_single_crystal_diffraction --zone-axis 110 --tilt-x-mrad 10 \
  --film-thickness-nm 8 --events 100000 --output results/au_110_tilt.dat
./build/au_single_crystal_diffraction --help
```

## 电子束参数和预览

```bash
./build/au_single_crystal_diffraction --electron-energy-kev 150 --beam-divergence-mrad 1 \
  --film-thickness-nm 5 --detector-distance-mm 400 --events 1000 --output results/beam.dat
./build/au_single_crystal_diffraction --vis --electron-energy-kev 150 --beam-divergence-mrad 1
```

`--electron-energy-kev` 设置电子动能，默认 200 keV，范围 50–1000 keV。`--beam-divergence-mrad` 设置两个横向斜率各自的高斯标准差，默认 0 mrad，范围 0–20 mrad。未穿过金膜的电子计为未命中。

单晶模型在两个横向斜率的 ±4σ 网格上计算衍射概率，并对实际入射方向的邻近点做双线性插值。超过网格的概率采用边界点，出射方向仍按实际入射方向计算。`--divergence-grid-subdivisions` 设置每个 σ 的网格间隔数（默认 1，范围 1–4）。比较不同网格精度可以检查对衍射强度的影响。DAT 中的 `model_bragg_probability` 记录轴向入射的概率。

在 Ubuntu 图形会话中使用 `--vis` 可打开 Geant4 的 Qt/OpenGL 预览，显示金膜、探测器和轨迹。预览默认运行 24 个电子，可用 `--events` 调整。指定 `--output` 时保存首次预览的 DAT。仅需批处理时可用 `-DAU_ELECTRON_WITH_VIS=OFF` 编译。

## DAT 与斑点坐标

DAT 使用制表符分隔。首行记录束能、样品取向、膜厚、探测几何和倒易空间截断。第 2 行是列名，末行汇总直射、衍射以及未命中计数。Origin 导入时可以将以 `#` 开头的行设为注释。

每条记录包含事例和轨迹号、探测器入射坐标、动能、动量方向、相对直射轴的散射角、到达时间、衍射标记和带符号的 `h k l`。默认 [001] 设置下，筛选 `diffracted = 1`，用 `x_mm` 与 `y_mm` 绘制等比例散点图。Au (200) 的中心约在 `(+6.15, 0) mm`，Au (020) 约在 `(0, +6.15) mm`，Au (220) 约在 `(+6.15, +6.15) mm`，其余对称斑点按带符号的晶面指数分布。

## 物理模型

薄膜中的弹性衍射采用布洛赫波的多束耦合形式。程序在指定晶带轴的零级劳厄区内筛选 FCC 允许的反射，并用 Lobato–Van Dyck 中性 Au 电子散射因子计算各束之间的耦合。正向出射方向由相对论电子波长和出射面的横向波矢匹配确定。各束振幅从入射面传播至给定厚度，强度为传播后振幅的模平方。Geant4 按该强度采样电子的出射束，并输运至探测面。探测器边缘会裁去部分高角电子。

默认倒易矢量截断为 `6 Å⁻¹`。在默认膜厚和 [001] 取向下，截断从 6 提高到 8 Å⁻¹ 时，模型的总衍射概率从 26.82% 变为 27.21%。可用 `--g-max-inv-a` 对其他膜厚和取向做同样的检查。高阶劳厄区、非弹性能损、热漫散射、样品缺陷和实际探测器响应需额外建模。当前探测器记录理想入射位置。

公式和参数依据见 [IUCr 电子衍射与布洛赫波](https://it.iucr.org/Cb/ch4o3v0001/ch4o3.html)、[Lobato–Van Dyck 散射因子](https://doi.org/10.1107/S205327331401643X) 和 [Au 晶格常数](https://pure.rug.nl/ws/files/108352598/PhysRevLett.122.160801.pdf)。

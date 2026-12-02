# 200 kV 金薄膜电子衍射

Windows 控制台与编译步骤见[仓库首页](../README.md)。

模型在真空中用 200 kV 加速电压对应的 200 keV 单能准直电子照射多晶金薄膜。Geant4 跟踪每个电子，金膜区域用自定义快速仿真模型采样出射方向，平面探测器记录每个到达电子的入射状态。

| 部件 | 默认设置 |
|---|---|
| 电子源 | `z = −5 mm`，沿 `+z`，发射点在直径 10 μm 的圆盘内均匀抽样 |
| 金薄膜 | 中心 `z = 0`，面积 2 × 2 mm²，厚 5 nm，随机取向的面心立方多晶，晶格常数 4.0782 Å |
| 探测平面 | `z = 500 mm`，垂直于束轴，有效面积 80 × 80 mm²，理想位置计数 |

仿真用相对论电子波长和布拉格定律计算衍射环角度。各允许的 FCC 晶面族按重数、晶面间距和弹性电子结构因子计算运动学积分强度。模型覆盖 `g = 1/d ≤ 3 Å⁻¹` 的反射，方位角均匀，默认给反射角加 0.25 mrad 的高斯标准差。剩余概率分配给直射束。运动学近似适合验证衍射环位置和探测面几何。实验强度还受多重相干散射、织构、非弹性散射、热漫散射和探测器材料响应影响，这些效应需要额外建模。当前电子在金膜中只进行一次有效的弹性衍射采样。

公式和参数见 [IUCr 电子粉末衍射](https://onlinelibrary.wiley.com/iucr/itc/Ha/ch2o4v0001/sec2o4o2/)、[Au 晶格常数](https://pure.rug.nl/ws/files/108352598/PhysRevLett.122.160801.pdf) 及 [Lobato–Van Dyck 电子散射因子](https://doi.org/10.1107/S205327331401643X)。

## 编译和运行

在项目目录中执行以下命令。工程用当前虚拟机的 Geant4 11.0.3 验证。

```bash
source /opt/geant4/geant4-install/bin/geant4.sh
cmake -S . -B build -DGeant4_DIR=/opt/geant4/geant4-install/lib/Geant4-11.0.3 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/au_electron_diffraction --events 100000
```

默认结果写到 当前工作目录下的 `au_electron_hits.dat`。正常结束后替换同名文件。用 `--output 其他文件.dat` 保留前一次结果或直接保存到本地。

```bash
./build/au_electron_diffraction --film-thickness-nm 3 --detector-distance-mm 400 \
  --detector-width-mm 60 --events 100000 --seed 42 --output results/au_3nm.dat
./build/au_electron_diffraction --help
```

## 电子束参数和预览

```bash
./build/au_electron_diffraction --electron-energy-kev 150 --beam-divergence-mrad 1 \
  --film-thickness-nm 5 --detector-distance-mm 400 --events 1000 --output results/beam.dat
./build/au_electron_diffraction --vis --electron-energy-kev 150 --beam-divergence-mrad 1
```

`--electron-energy-kev` 设置电子动能，默认 200 keV，范围 50–1000 keV。`--beam-divergence-mrad` 设置两个横向斜率各自的高斯标准差，默认 0 mrad，范围 0–100 mrad。未穿过金膜的电子计为未命中。

`--ring-sigma-mrad` 设置散射后的衍射环展宽。改变束流能量会同时改变衍射环半径和允许的膜厚，模型会检查总衍射概率是否超过 1。

在 Ubuntu 图形会话中使用 `--vis` 可打开 Geant4 的 Qt/OpenGL 预览，显示金膜、探测器和轨迹。预览默认运行 24 个电子，可用 `--events` 调整。指定 `--output` 时保存首次预览的 DAT。仅需批处理时可用 `-DAU_ELECTRON_WITH_VIS=OFF` 编译。

## DAT 内容

制表符分隔，每条数据行对应探测面第一次接收到的一个电子。首行记录仿真参数，第 2 行是列名，末行汇总直射、衍射和未命中计数。首末行以 `#` 开头。方向列是单位动量向量，`scatter_mrad` 是相对束轴的出射角。每条记录包含事例和轨迹编号、入射位置、动能、方向、散射角、到达时间、衍射标记和晶面族 `h k l`。

在 Origin 导入时使用制表符分隔，将以 `#` 开头的行设为注释。筛选 `diffracted = 1`，用 `x_mm` 和 `y_mm` 绘制等比例散点图。直射束对应 `diffracted = 0` 和 `h = k = l = 0`。默认距离下，Au {111}、{200} 和 {220} 的环半径分别约为 5.33、6.15 和 8.70 mm。

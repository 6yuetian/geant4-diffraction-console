# 钨透射靶与金单晶 X 射线衍射

Windows 控制台与编译步骤见[仓库首页](../README.md)。

独立的 C++17 项目。Geant4 使用 `G4MTRunManager` 输运电子并生成 X 射线。工作线程在钨靶下游收集光子，并按所选装置计算金单晶衍射。单色模型保留原有平面探测模式，也支持样品旋转和半圆柱探测。白光劳厄模型支持带圆孔光阑的透射几何和近靶发散束几何。结果由主线程汇总为 DAT。

## 编译和运行

在当前虚拟机上使用支持多线程的 Geant4 11.0.3。若终端尚未载入 Geant4 的材料与物理数据库路径，可先执行环境脚本。

```bash
cd TungstenAuDiffraction
source /opt/geant4/geant4-install/bin/geant4.sh
cmake -S . -B build -DGeant4_DIR=/opt/geant4/geant4-install/lib/Geant4-11.0.3
cmake --build build -j 16
```

```bash
# 单能准直光束校验
./build/tungsten_au --mode mono --threads 16 --events 1000 --output results/my_mono

# 电子束、钨靶、双晶、金膜和探测面
./build/tungsten_au --mode tungsten --threads 16 --events 8000000 \
  --au-thickness-nm 100 --seed 143597 --output results/my_tungsten
```

原有平面探测模式在批处理省略 `--output` 时，钨靶模式写入当前工作目录下的 `results/tungsten`，单能模式写入 `results/mono`。每次仿真正常结束后，程序会在同一输出目录中替换四份结果 DAT，并保留目录中的其他文件。用 `--output` 可指定结果目录。默认使用 16 个线程，也可用 `--threads` 改变。完整参数见 `./build/tungsten_au --help`。用 `--au-rock-urad` 可在单色模型中设置金膜的参考偏角。用 `--mode mono --energy-kev` 可改变校验光子的能量。

用 `--shared-output 路径` 将本地 DAT 另外保存到指定目录。默认仅保存本地 DAT。

仿真期间，终端中的 `Progress` 显示已完成事例数、百分比、已用时间及预计剩余时间。终端约每秒更新，重定向到日志时约每 5 秒记录一次。进度达到 100% 后，程序会写出本地 DAT 。

## 单色 XRD 的旋转扫描

从项目根目录运行以下命令。

```bash
./build/tungsten_au --mode tungsten --scan-macro macros/rotation.mac --threads 16
```

宏按固定顺序逐角度曝光，每个角度独立运行 Geant4。样品与晶格绕实验室 `+Y` 轴一起转动，角度相对 59.318847 keV 的 Au(111) 参考设置，包含 `--au-rock-urad` 给出的零位修正。双晶单色器保持固定。宏给出的范围是 −0.5° 至 +0.5°、步长 0.025°，共 41 个角度，每个角度 100 万初级粒子。可用下面的命令快速验证峰位。

```bash
./build/tungsten_au --mode mono --scan-macro macros/rotation.mac --events 1000 \
  --output results/rotation_check --no-shared-output
```

宏支持 `/xrd/scan/range 起点 终点 步长`、`/xrd/scan/angle 角度` 和 `/xrd/scan/events 每角度事例数`。角度单位为度，可指定多个范围或离散角。输入角度范围为 −85° 至 +85°，以保持目前的透射入射面。命令行 `--events` 优先于宏里的事例数。批处理时，终端显示已扫描角度和当前曝光的事例进度。编译目录内也有 `macros/rotation.mac`。

旋转扫描按 FCC 选择规则检查 `|h|、|k|、|l| ≤ 4` 的反射。样品中心是半圆柱探测器的轴心，半径 60 mm，Y 向有效高度 60 mm，覆盖下游 −90° 至 +90°，每 0.1° 汇总一个角箱。文件 `results/rotation/rotation_scan.dat` 包含所有曝光和角箱，包括零计数。Origin 可用 `rotation_deg`、`detector_2theta_deg` 和 `photons_per_primary` 绘制二维强度图。对每次曝光的同一强度列在探测器角度上求和，即得到摇摆曲线。`Au111_family_photons_per_primary` 是 Au {111} 的子集，`Si333_channel_photons_per_primary` 是入射到金膜的 Si(333) 谐波对总图样的贡献。

## 白光劳厄透射

```bash
./build/tungsten_au --mode white-laue --threads 16 --events 1000000
```

电子束与钨靶参数沿用单色模型。默认在钨靶背面下游 10 mm 处放直径 1 mm 的同轴圆孔，金膜放在孔后 1 mm。以钨靶背面 `z=5.020 mm` 为焦点距离的参考，光阑、金膜入射面和探测面分别位于 `z=15.020 mm`、`16.020 mm` 和 `76.020 mm`。探测器仍是距金膜 60 mm 的 120 × 120 mm² 平面，像素尺寸为 0.25 mm。点源近似下发散半角约为 2.86°。

```bash
# 显式给出默认的光阑参数
./build/tungsten_au --mode white-laue --threads 16 --events 1000000 \
  --laue-aperture-distance-mm 10 --laue-aperture-diameter-mm 1 --laue-aperture-to-au-mm 1

# 近靶白光几何，复现原有的不加光阑模型
./build/tungsten_au --mode white-laue --laue-no-aperture --threads 16 --events 1000000
```

`--laue-gap-um` 用于近靶发散束，自带切换到无光阑几何的效果。近靶间隙默认 10 μm，可在 10–10000 μm 之间设置。带光阑时，以每条 Geant4 光子在离靶交接面的位置和方向与光阑平面求交，只有落在圆孔内的光子参与金膜衍射。圆孔是理想几何接受口，孔壁散射和透射需另建模。近靶和带光阑两种几何都保留白光能谱。

小孔通量很低，测试运行可能只有少数光子通过，甚至出现全零图样。摘要中的 `after_aperture_photons` 统计通过圆孔的全部前向光子，`after_aperture_photons_in_diffraction_band` 统计其中位于 5–200 keV 的光子。再与 `events_contributing_to_detector` 对照，即可判断损失来自圆孔接受范围，还是来自晶体取向和探测覆盖。

默认金膜的晶轴 [100]、[010]、[001] 分别沿实验室 X、Y、Z。`--laue-tilt-x-deg`、`--laue-tilt-y-deg` 依序转动晶格取向，膜面仍垂直于 Z。`--laue-max-index` 设置三个米勒指数绝对值的上限，默认是 4。光学计分覆盖 **5–200 keV**，包括钨的连续谱和特征线。逐个允许的 FCC 反射计算有限厚度双波透射效率和二维落点，强度为加权和。此近似适用于独立反射；同时激发时的多波耦合、直射束和背景散射未纳入图样。钨靶后到达交接面的电子数量只记入摘要，金膜内的电子输运需另外建模。

| 文件 | 内容 |
|---|---|
| `laue_hits.dat` | 每条加权命中的事例号、轨迹号、带符号的 `h k l`、二维坐标、能量、散射角和光子权重。 |
| `laue_pattern.dat` | 完整二维像素网格。用 `x_mm`、`y_mm` 与每电子每像素的加权衍射光子数在 Origin 绘图，X 与 Y 采用相同显示比例。 |
| `laue_summary.dat` | 几何、晶体取向、能量范围、贡献事例数、归一化强度与 Monte Carlo 标准误。 |

带光阑的批处理默认输出到 `results/white_laue_collimated`。无光阑几何继续使用 `results/white_laue` 。各几何分别覆盖对应的 DAT 文件，也支持 `--output`、`--shared-output` 和 `--no-shared-output`。

## 毛细管聚焦白光劳厄

```bash
./build/tungsten_au --mode white-laue --laue-capillary --threads 16 --events 1000000
```

| 元件 | 默认位置或尺寸 |
|---|---|
| 第一焦点 | 钨靶背面，`z=5.020 mm` |
| 毛细管入口 | 第一焦点下游 12 mm，`z=17.020 mm` |
| 毛细管出口 | 反射段长 110 mm，`z=127.020 mm` |
| 金膜入射面 | 出口下游 20 mm，位于第二焦点 `z=147.020 mm` |
| 二维探测面 | 金膜下游 60 mm，`z=207.020 mm` |

毛细管用旋转椭球的一段表示，默认半短轴 0.10 mm。入口距源 12 mm 和反射段长 110 mm 参考 Lynch 等的实验。半短轴和出口工作距是此处选取的仿真假设。用 `--capillary-source-to-inlet-mm`、`--capillary-length-mm`、`--capillary-working-distance-mm`、`--capillary-semi-minor-mm` 可分别修改这四个尺寸。金膜跟随第二焦点，探测面跟随金膜。用 `--mode white-laue` 可运行作为对照的圆孔几何。

光线从钨靶后的 Geant4 交接面出发。在 5–200 keV 的计算能区中，进入毛细管的光线可以穿过空心管，也可以在椭球内壁发生一次镜面反射。程序用硼硅玻璃的临界角近似和 NIST 质量衰减系数计算光滑界面的掠入射 Fresnel 反射率，将它乘入原光子权重。聚焦性能取决于能量、入射方向和钨靶的实际发射位置。模型采用理想内壁，表面粗糙度、形貌误差、孔壁透射和多次反射需另建模。

毛细管结果写入 `results/white_laue_capillary`。`laue_hits.dat` 在原有十列后附加 `capillary_reflected`，`1` 表示该衍射命中的入射光曾被内壁反射，`0` 表示由空心管直通。二维图样是两种光路上金膜衍射贡献的和。摘要记录直通和反射的光线条数、反射分量的归一化通量、继而被金膜衍射的归一化通量，以及反射光到达金膜时相对轴线的加权均方根半径和角度。小入口下短试跑可能只有少数光线进入毛细管。

参数依据见 [实验室白光劳厄毛细管](https://doi.org/10.1063/1.2437777)、[单反射椭球毛细管光学](https://doi.org/10.1107/S0909049505038562)、[硼硅玻璃临界角近似](https://ntrs.nasa.gov/api/citations/19980020931/downloads/19980020931.pdf) 和 [NIST Pyrex 衰减数据](https://physics.nist.gov/PhysRefData/XrayMassCoef/ComTab/pyrex.html)。

## 可视化窗口

在 Ubuntu 虚拟机的图形桌面中打开终端，运行以下命令查看装置和粒子轨迹。

```bash
cd TungstenAuDiffraction
source /opt/geant4/geant4-install/bin/geant4.sh
./build/tungsten_au --vis --events 10
```

上述命令用单线程预览 10 个事例。窗口中青色和绿色是 Geant4 输运的电子和光子，橙色是经过双晶和金膜并由金膜后表面出射的 59.319 keV 设计光路。晶体和探测面按光学模型的位置、角度和有效尺寸绘制。可用鼠标旋转和缩放，也可在 Geant4 的命令栏执行 `/run/beamOn 10` 查看新的轨迹。

用以下命令打开旋转扫描装置的静态展示。程序固定在扫描宏中最接近 0° 的角度，默认宏会选中 0°。窗口启动时直接显示几何，无需先运行事例。

```bash
./build/tungsten_au --mode tungsten --vis --scan-macro macros/rotation.mac
```

默认角度下，金膜绕 Y 轴相对垂直入射的位置倾斜约 2.54°。紫色虚线是 Au(111) 晶面在散射平面内的方向，橙色线是 59.319 keV 参考光路。绿色半圆柱面以金膜为轴心，半径 60 mm、高 60 mm、覆盖下游 180°。可在命令栏输入 `/vis/viewer/set/viewpointVector 0 1 0`，沿旋转轴俯视装置。

加 `--mode white-laue` 可查看圆孔、金膜和二维探测器的布置。加 `--laue-no-aperture` 可查看近靶布置，加 `--laue-capillary` 可在窗口中显示毛细管内壁轮廓。可用 `--events` 修改首次预览的事例数。若希望保存首次预览的 DAT，指定 `--output`。正式的大事例运行省略 `--vis`，程序以默认 16 线程在后台计算并保存 DAT。只用于无图形界面的计算机可用 `-DTUNGSTEN_AU_WITH_VIS=OFF` 构建。

用 `./build/tungsten_au --mode white-laue --vis --events 100000` 可预览 10 万个初级电子。黄色线是通过光阑或毛细管后、在 5–200 keV 计分范围内到达金膜的光线。橙色线是金膜到探测面的加权衍射分支。终端报告两类光路各有多少条。开启窗口后，可在命令栏用 `/run/beamOn 100000` 运行新一批，再用 `/vis/viewer/rebuild` 绘制该批光路。

## 可调电子源和装置尺寸

```bash
./build/tungsten_au --mode tungsten --electron-energy-kev 250 --beam-divergence-mrad 2 \
  --tungsten-thickness-um 35 --tungsten-to-sample-mm 130 --detector-distance-mm 90 \
  --events 10000 --output results/my_geometry --no-shared-output
```

- `--electron-energy-kev` 设置钨靶入射电子的动能，默认 200 keV，范围 10–1000 keV。`--mode mono --energy-kev` 设置校验光子的能量。
- `--beam-divergence-mrad` 设置两个横向斜率各自的高斯标准差，默认 0 mrad，范围 0–100 mrad。白光劳厄的光阑接受角由装置尺寸决定。白光光学计分的上限为电子能量与 200 keV 中较小的值。
- `--tungsten-thickness-um` 默认 20 μm，范围 1–1000 μm。钨靶下游交接平面随靶后表面移动，间隔保持 10 μm。
- `--tungsten-to-sample-mm` 在 `tungsten` 和 `mono` 的双晶光路中设置钨后表面到金膜的轴向距离。省略时金膜仍在 `z=120 mm`。白光劳厄用光阑、近靶间隙或毛细管参数设置样品位置。
- `--detector-distance-mm` 设置金膜到平面探测器的轴向距离。旋转扫描中该参数为半圆柱探测器的半径。默认值为 60 mm，范围 2–2000 mm。批处理和可视化使用相同的几何参数。

### 双晶光路的光阑

- `--collimator-distance-mm` 设置钨靶后表面到准直光阑的轴向距离，单位 mm。光阑须位于靶后交接面和第一块硅晶体上游边缘之间。省略时沿用 `z = 40 mm`。
- `--collimator-diameter-mm` 设置圆孔直径，范围 0.001–50 mm。省略时使用原有 0.024 × 6 mm 矩形狭缝。平面探测、旋转扫描和可视化使用同一光阑几何。

例如在普通钨靶光路中，将直径 1 mm 的光阑放在距靶后表面 25 mm 处。

```bash
./build/tungsten_au --mode tungsten --collimator-distance-mm 25 --collimator-diameter-mm 1 \
  --events 10000 --output results/circular_aperture --no-shared-output
```

白光劳厄圆孔光路使用 `--laue-aperture-distance-mm` 和 `--laue-aperture-diameter-mm`，保留单独的样品布局。

## 原有单色平面探测的默认几何

| 部件 | 设定 |
|---|---|
| 电子源 | 单电子动能 200 keV，`z=0`，沿 `+z`。发射位置在直径 10 μm 的圆盘上均匀分布。 |
| 钨靶 | 半径 1 mm，前面 `z=5.000 mm`，后面 `z=5.020 mm`。在 `z=5.030 mm` 的下游平面采集位置、方向及能量。 |
| 准直 | `z=40 mm` 的理想矩形孔，宽 24 μm、高 6 mm。 |
| 双晶单色器 | 两个平行的对称布拉格 Si(111) 反射面，中心 `(x,z)=(0,60)` 和 `(2.003,90) mm`。用 59.318847 keV 设定晶面角，含折射修正后约 1.9102°。双反射后的直通轴偏置约 2.003 mm。 |
| Au 薄膜 | 入射面中心为 `(x,z)≈(2.003,120) mm`，有效面积 10 × 30 mm²。假设是平坦、无应变的单晶，Au(111) 晶面垂直于膜面，膜面法线与入射束夹角约 2.5434°。默认厚度 100 nm。 |
| 探测平面 | `z=180 mm`，距金膜 60 mm。Au(111) 设计斑点距直射轴约 5.34 mm。相对单色器直通轴的范围为 `x=-5…20 mm`、`y=-30…30 mm`，像素宽 0.1 mm。 |

钨靶使用 Livermore、原子荧光、PIXE 和 Bearden 实测线能量表。本机 Geant4 的 Bearden 表给出的 W Kα₁ 和 Kα₂ 分别为 59.31824、57.9817 keV，二者由 Geant4 本身采样产生。Si 双晶选择厚晶体极限的对称布拉格反射。Au 使用有限厚度的双波动力学劳厄透射模型，包含晶体吸收。金膜背面的出射方向由表面切向波矢守恒确定，从膜内中面开始计算代表性的衍射光路，并在背面检查有效口径。计算使用 Cromer–Mann 形状因子及 NIST FFAST 异常散射因子，并追踪 σ 和 π 分量。光源按非偏振处理。

主通道覆盖 57–62 keV 的 Si(111) 和 Au(111)，并在 170–186 keV 检查同轴的 Si(333) 和 Au(333) 谐波。光学计分的角度范围是在 Si 反射峰两侧各 32 个 Darwin 半宽。Au 只计算与薄膜表面垂直的这一族平行晶面。探测模型记录衍射分支，像素响应为理想计数平面。模型的实验比较还需金膜的实际尺寸、厚度、取向、应变和探测器响应。

钨靶模式默认利用准直前源的轴对称性。对出射光子绕 `z` 旋转位置和方向，共同保留二者的关联，只在能落入 Si 反射角区间的方位角上抽样，并按该区间的方位角概率加权。后续权重乘以双晶和金膜的反射概率。`--azimuth-samples 0` 可直接追踪 Geant4 的原始方位角，效率较低。多个记录可以来自同一个 Geant4 光子，图样由权重求和，统计误差按初级电子聚类计算。

## DAT 文件

各文件用空白分隔，`#` 开头的行标注列名和单位。

| 文件 | 内容 |
|---|---|
| `detector_hits.dat` | 事例号、轨迹号、衍射阶次、相对直射轴的二维落点、能量、Au 散射角、光子权重。 |
| `diffraction_pattern.dat` | 250 × 600 的完整二维像素栅格。四列依次为 `x_mm`、`y_mm`、Au(111) 和 Au(333) 的每初级粒子加权计数。绘图时用前两列作坐标、第三列作强度。 |
| `spectrum.dat` | 每 0.1 keV 的钨靶下游、双晶出射和金膜衍射探测谱，均归一到每个初级粒子。 |
| `summary.dat` | 几何参数、种子、线程数、独立贡献事例数、计数和 Monte Carlo 标准误。 |

当前劳厄结果在 `results/laue_mono_validation` 和 `results/laue_tungsten_4m`。原有 `results/mono_validation` 和 `results/tungsten_8m` 对应早期的金膜布拉格反射几何和 300 mm 的探测位置。窄角接受度使通过整条链路的独立事例较少，判断强度的统计精度时应同时查看贡献事例数与标准误。

## 计算依据

- [IUCr 单晶旋转与多色劳厄几何](https://xrpp.iucr.org/Cc/wf5157/wf5157.html)
- [Geant4 Livermore 模型](https://geant4.web.cern.ch/documentation/pipelines/master/prm_html/PhysicsReferenceManual/electromagnetic/introduction/livermore.html)
- [NIST 钨特征 X 射线](https://physics.nist.gov/cgi-bin/XrayTrans/search.pl?element=W&lower=&units=eV&upper=)
- [ESRF Si(111) 双晶单色器](https://www.esrf.fr/home/UsersAndScience/Experiments/BM05/BeamlineGuide/OpticsHutch/TwoCrystalsMonochromator.html)
- [布拉格反射与劳厄透射的双波动力学公式](https://xrt.readthedocs.io/raycing-materials.html#xrt.backends.raycing.materials.Crystal.get_amplitude)
- [对称劳厄透射几何](https://journals.iucr.org/s/issues/2024/06/00/gy5062/)
- [NIST FFAST form factors](https://github.com/usnistgov/FFAST.jl/tree/master/data)
- [ESRF DABAX Cromer–Mann 系数](https://ftp.esrf.fr/scisoft/DabaxFiles/f0_CromerMann.dat)
- [Au 晶格常数](https://scholarsmine.mst.edu/matsci_eng_facwork/2952/)

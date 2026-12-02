# Geant4 衍射仿真控制台

用一个 Windows 桌面界面配置、运行和预览三种金晶体衍射模型。批处理在选定的结果目录下为每次运行创建子目录，保存 DAT、参数和日志。旋转扫描会额外保存本次使用的 `rotation.mac`。

| 模型 | 仿真内容 |
| --- | --- |
| [TungstenAuDiffraction](TungstenAuDiffraction/) | 钨靶 X 射线、Si(111) 双晶单色、单能校验、白光劳厄和角度扫描 |
| [AuSingleCrystalElectronDiffraction](AuSingleCrystalElectronDiffraction/) | 单晶金薄膜电子衍射，支持晶带轴、样品倾角及入射方向相关的布洛赫波快模拟 |
| [AuElectronDiffraction](AuElectronDiffraction/) | 多晶金薄膜电子衍射环，束流发散和环展宽可分别设置 |

高级设置提供 Livermore、Penelope 和 Geant4 EM Option 4，以及材料内最大步长、跟踪能量下限、次级粒子产生截断和连续能损设置。两个电子项目可选快模拟来计算布拉格衍射，也可用标准电磁配置做材料输运对照。每个物理选项的适用范围在界面中显示。

## Windows 环境

- Python 3.10 或以上，安装 Tcl/Tk 支持。桌面界面使用 Python 标准库。
- Geant4 11.4.x 的 64 位 Windows 安装，含多线程、Win32 UI、ToolsSG 的 Windows OpenGL 支持及物理数据。数据集默认读取 Geant4 安装目录的 `share/Geant4/data`。已验证的版本为 11.4.3，所需数据集版本见 `console/paths.example.json`。 [Geant4 安装指南](https://geant4.web.cern.ch/documentation/dev/ig_html/InstallationGuide/)
- Visual Studio C++ x64 工具链与所用 Geant4 构建匹配，另需 CMake 和 Ninja。用 MSVC v143 构建的 Geant4 可在安装了 v143 的 Visual Studio 2022 或 2026 开发者环境中编译本项目。
- 可选 Origin for Windows。导出功能使用 Origin 的 COM、LabTalk `run -pyf` 和 Origin 内嵌 Python。从运行结果生成可编辑工作簿和初步图形，保存为 `.opju`。

## 构建与启动

在 x64 Visual Studio Developer PowerShell 中切到仓库根目录，按实际位置替换 Geant4 安装路径后运行：

```powershell
.\build-windows.ps1 -Geant4Home 'C:\Geant4-11.4'
Copy-Item -LiteralPath .\console\paths.example.json -Destination .\console\paths.json
```

在 `console/paths.json` 填写 `geant4_home`。相对路径以该文件所在目录为基准。`default_results` 和 `origin_results` 分别设置仿真结果目录和 Origin 工程目录。使用 Qt 版 Geant4 时可按实际需要填写 `qt_bin` 和 `qt_plugins`。JSON 中的 Windows 路径示例为 `C:/Geant4-11.4`。

双击 `console/geant4_console.pyw` 启动。可用 Windows 的“发送到 → 桌面快捷方式”将它放到桌面。若系统尚未关联 `.pyw`，使用 Python 安装目录下的 `pythonw.exe` 打开脚本。

选择模型和光路后，可以运行正式仿真，或设置独立的预览事件数后打开 OpenGL 预览。扫描预览使用扫描网格上最接近 0° 的角度。CAD 导入支持闭合的二进制和 ASCII STL，需要设置长度单位、材料和位置。STEP、IGES 文件可先在 CAD 软件中导出为 STL。

旧版 Linux 命令行使用方式和各 DAT 输出字段见模型目录中的说明。物理参数与统计结果可用于模拟分析，实验强度仍需用具体样品、仪器和探测器条件校验。

## 源码与依赖

本仓库提供三个模型、桌面控制台、扫描示例宏及 Windows 构建脚本。Geant4、物理数据集、编译器、Python 和 Origin 独立安装，使用其各自的许可。仓库暂未声明项目源码许可证。

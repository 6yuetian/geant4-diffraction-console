"""Advanced physics options shared by the form and the process launcher."""
from dataclasses import dataclass
import json
import os
from pathlib import Path
import tempfile

from model_config import number


@dataclass(frozen=True)
class PhysicsModel:
    key: str
    label: str
    scope: str


EM_MODELS = (
    PhysicsModel("livermore", "Livermore 低能电磁",
                 "面向低能电子与光子的材料输运，使用 Livermore 数据处理光电、瑞利等过程。"
                 "各过程的能量适用区间不同。"),
    PhysicsModel("penelope", "Penelope 低能电磁",
                 "专用低能模型用于 1 GeV 以下的光子、电子和正电子，可与 Livermore 交叉比较；"
                 "高能部分使用 EM Option 4 的配置。"),
    PhysicsModel("option4", "Geant4 EM Option 4",
                 "精细电磁输运选项，适合比较能损与多重散射。薄层结果应检查步长与产生截断的收敛性。"
                 "各过程的能量适用区间不同。"),
)
FAST_MODELS = {
    "AuSingleCrystalElectronDiffraction": PhysicsModel(
        "fast", "单晶布洛赫波快模拟", "项目输入范围 50–1000 keV，金膜厚 0.1–100 nm。"
        "计算指定晶带轴附近的相干弹性衍射，基组大小由倒易矢量截断决定。"),
    "AuElectronDiffraction": PhysicsModel(
        "fast", "多晶金运动学快模拟", "项目输入范围 50–1000 keV，金膜厚 0.1–100 nm。"
        "适用于随机取向多晶薄膜的弹性衍射环。总衍射概率超过 1 时程序会拒绝该厚度。"),
}


def available_models(model):
    if model.key == "TungstenAuDiffraction":
        return EM_MODELS
    return FAST_MODELS[model.key], *EM_MODELS


def applicability(model, selection):
    if selection.key == "fast":
        return selection.scope
    if model.key == "TungstenAuDiffraction":
        extent = "适用段为钨靶的 Geant4 输运。电子源可设 10–1000 keV。下游解析衍射由所选光路配置。"
    else:
        extent = ("适用段为金膜和 CAD 材料的体输运。电子源可设 50–1000 keV。"
                  "这是独立对照模式，输出初级电子的透射、散射和能损结果，布拉格命中为零。")
    return selection.scope + "\n" + extent


def field(key, label, flag, lower, upper, unit, hint):
    return number(key, label, flag, "", lower, upper, unit, hint, kind="optional")


TRACKING = (
    field("step_max_um", "带电粒子最大步长", "--max-material-step-um", 0.001, 100000, "μm",
          "材料实体内单步硬上限。真空没有此步长限制。"),
    field("electron_min_kev", "电子／正电子跟踪下限", "--electron-min-kev", 0, 1000, "keV",
          "低于该动能时终止跟踪，0 或留空表示无额外限制。"),
    field("photon_min_kev", "光子跟踪下限", "--photon-min-kev", 0, 1000, "keV",
          "低于该能量时终止 γ 跟踪，只在电磁模式生效。"),
)
ELECTROMAGNETIC = (
    field("production_cut_um", "次级粒子产生截断", "--production-cut-um", 0.001, 100000, "μm",
          "按材料换算为次级粒子产生阈值。留空为项目的 0.1 μm。"),
    field("step_fraction", "能损步长比例 dR/R", "--step-fraction", 0.001, 1, "",
          "和最终射程参数一起填写。这是能损算法的步长函数。"),
    field("final_range_um", "能损最终射程 finalRange", "--step-final-range-um", 0.001, 100000, "μm",
          "两项都留空时，钨靶采用 0.2 / 2 μm，电子电磁对照采用构造器预设。"),
    field("stopping_kev", "连续能损停止能量", "--em-stopping-kev", 0.01, 1000, "keV",
          "由能损过程处理的 e± 停止阈值。留空采用该电磁构造器预设。"),
)
FIELDS = (*TRACKING, *ELECTROMAGNETIC)
EM_ONLY = frozenset([TRACKING[-1].key, *(item.key for item in ELECTROMAGNETIC)])


def settings(model, raw=None):
    raw = raw or {}
    choices = {choice.key: choice for choice in available_models(model)}
    selected = raw.get("model", next(iter(choices)))
    if selected not in choices:
        raise ValueError("当前仿真模型不支持此物理选项。")
    model_choice = choices[selected]
    normal = {"model": selected}
    flags = ["--physics-model", selected]
    for item in FIELDS:
        raw_value = raw.get(item.key)
        value = None if selected == "fast" and item.key in EM_ONLY else item.read(
            "" if raw_value is None else str(raw_value))
        normal[item.key] = value
        if value is not None:
            flags.extend((item.flag, value))
    if bool(normal["step_fraction"]) != bool(normal["final_range_um"]):
        raise ValueError("请同时填写能损步长比例和最终射程，或将两项都留空。")
    return model_choice, normal, flags


def profile_path(app_dir, model, mode):
    return Path(app_dir) / "physics-settings" / f"{model.key}_{mode.key}.json"


def read_profile(app_dir, model, mode):
    path = profile_path(app_dir, model, mode)
    if not path.is_file():
        return {}
    saved = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(saved, dict):
        raise ValueError("高级设置文件格式无效。")
    return saved


def save_profile(app_dir, model, mode, raw):
    _, validated, _ = settings(model, raw)
    path = profile_path(app_dir, model, mode)
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=path.stem + "_", suffix=".tmp", dir=path.parent)
    temporary = Path(name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            json.dump(validated, stream, indent=2)
            stream.write("\n")
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)

"""各模型的参数、命令行入口和输出约定。"""
from dataclasses import dataclass, replace
from decimal import Decimal, InvalidOperation
import math


@dataclass(frozen=True)
class Field:
    key: str
    label: str
    flag: str
    default: str
    low: object = None
    high: object = None
    unit: str = ""
    hint: str = ""
    kind: str = "number"
    choices: tuple = ()

    def read(self, value):
        value = value.strip().replace("−", "-")
        if self.choices:
            if value in self.choices:
                return value
            raise ValueError(f"{self.label}请选择 {'、'.join(self.choices)}。")
        if not value and self.kind == "optional":
            return None
        try:
            number = Decimal(value)
            if (len(value) <= 32 and number.is_finite()
                    and Decimal(str(self.low)) <= number <= Decimal(str(self.high))
                    and (self.kind != "integer" or number == number.to_integral_value())):
                return str(int(number)) if self.kind == "integer" else str(number)
        except InvalidOperation:
            pass
        type_hint = "整数，" if self.kind == "integer" else ""
        raise ValueError(f"{self.label}需要填写{type_hint}范围为 {self.low} 至 {self.high}。")


@dataclass(frozen=True)
class Mode:
    key: str
    label: str
    fields: tuple
    flags: tuple
    outputs: tuple
    scan: bool = False
    note: str = ""


@dataclass(frozen=True)
class Model:
    key: str
    label: str
    executable: str
    modes: tuple
    preview_events: str
    output_target: str
    extra_flags: tuple = ()


def number(key, label, flag, value, low, high, unit="", hint="", kind="number"):
    return Field(key, label, flag, str(value), low, high, unit, hint, kind)


def integer(key, label, flag, value, low, high):
    return number(key, label, flag, value, low, high, kind="integer")


ENERGY = number("energy", "电子动能", "--electron-energy-kev", 200, 10, 1000, "keV")
PHOTON = number("energy", "X 射线光子能量", "--energy-kev", "59.318847", 1, 200, "keV")
DIVERGENCE = number("divergence", "束流发散", "--beam-divergence-mrad", 0, 0, 100, "mrad / 轴")
EVENTS = integer("events", "事件数", "--events", 1000000, 1, 2000000000)
PREVIEW_EVENTS = replace(EVENTS, label="预览事件数")
TARGET = number("target", "钨靶厚度", "--tungsten-thickness-um", 20, 1, 1000, "μm")
FILM = number("film", "金膜厚度", "--au-thickness-nm", 100, 0.1, 1000000, "nm")
DETECTOR = number("detector", "金膜到探测面的距离", "--detector-distance-mm", 60, 2, 2000, "mm")
THREADS = integer("threads", "批处理线程数", "--threads", 16, 1, 256)
XRAY_SEED = integer("seed", "随机种子", "--seed", 143597, 1, 2147483647)
ELECTRON_SEED = replace(XRAY_SEED, default="75319")
SI = (
    number("sample", "钨靶后表面到金膜", "--tungsten-to-sample-mm", "", 1, 2000, "mm", "留空使用 z = 120 mm", "optional"),
    number("aperture_z", "钨靶后表面到光阑", "--collimator-distance-mm", "", 0.01, 42.5, "mm", "留空使用 z = 40 mm", "optional"),
    number("aperture_d", "光阑圆孔直径", "--collimator-diameter-mm", "", 0.001, 50, "mm", "留空使用 0.024 × 6 mm 矩形狭缝", "optional"),
    number("rock", "金膜零位偏角", "--au-rock-urad", 0, -10000, 10000, "μrad"),
)
SCAN = (
    number("start", "扫描起点", "", "-0.5", -85, 85, "°"),
    number("end", "扫描终点", "", "0.5", -85, 85, "°"),
    number("step", "步进角度", "", "0.025", 0.000001, 170, "°"),
)
FLAT_FILES = ("summary.dat", "spectrum.dat", "detector_hits.dat", "diffraction_pattern.dat")
WHITE_FILES = ("laue_summary.dat", "laue_hits.dat", "laue_pattern.dat")


def tungsten_mode(mono=False, scan=False):
    key = "mono" if mono else "tungsten"
    source = (PHOTON,) if mono else (ENERGY, DIVERGENCE, TARGET)
    event_field = (replace(EVENTS, label="每个角度的事件数") if scan else
                   replace(EVENTS, default="10000") if mono else EVENTS)
    detector = replace(DETECTOR, label="半圆柱探测器半径") if scan else DETECTOR
    label = ("旋转扫描 · 单能 X 射线" if mono else "旋转扫描 · 钨靶") if scan else (
        "单能 X 射线校验" if mono else "钨靶双晶单色")
    note = "两块固定 Si(111) 单色晶体位于 z = 60、90 mm。"
    if scan:
        note += "金膜绕 +Y 轴转动。预览显示最接近 0° 的扫描位置。"
    azimuth = (integer("azimuth", "方位角抽样数", "--azimuth-samples", 64, 0, 1024),) if not mono else ()
    fields = (*source, event_field, *(SCAN if scan else ()), FILM, detector, *SI, THREADS, *azimuth, XRAY_SEED)
    return Mode(("scan-" if scan else "") + key, label, fields, ("--mode", key),
                ("rotation_scan.dat",) if scan else FLAT_FILES, scan, note)


def white_mode(key, label, geometry, *flags):
    fields = (ENERGY, DIVERGENCE, EVENTS, TARGET, FILM, DETECTOR, *geometry,
              number("tilt_x", "金晶轴绕 X 倾角", "--laue-tilt-x-deg", 0, -180, 180, "°"),
              number("tilt_y", "金晶轴绕 Y 倾角", "--laue-tilt-y-deg", 0, -180, 180, "°"),
              integer("max_hkl", "最大晶面指数", "--laue-max-index", 4, 1, 8), THREADS, XRAY_SEED)
    return Mode(key, label, fields, ("--mode", "white-laue", *flags), WHITE_FILES,
                note="白光直接照射金膜。样品位置由本光路的几何参数决定。")


APERTURE = (
    number("laue_z", "钨靶后表面到圆孔", "--laue-aperture-distance-mm", 10, 0.01, 3000, "mm"),
    number("laue_d", "白光光阑圆孔直径", "--laue-aperture-diameter-mm", 1, 0.001, 3000, "mm"),
    number("laue_gap", "圆孔到金膜", "--laue-aperture-to-au-mm", 1, 0.001, 3000, "mm"),
)
CAPILLARY = (
    number("cap_in", "钨靶后表面到毛细管入口", "--capillary-source-to-inlet-mm", 12, 0.01, 3000, "mm"),
    number("cap_len", "反射段长度", "--capillary-length-mm", 110, 0.001, 3000, "mm"),
    number("cap_out", "出口到金膜", "--capillary-working-distance-mm", 20, 0.001, 3000, "mm"),
    number("cap_radius", "椭球半短轴", "--capillary-semi-minor-mm", "0.10", 0.001, 3000, "mm"),
)


def electron_model(single):
    key = "AuSingleCrystalElectronDiffraction" if single else "AuElectronDiffraction"
    label = "单晶金电子衍射" if single else "多晶金电子衍射"
    output = "au_single_crystal_hits.dat" if single else "au_electron_hits.dat"
    exe = "au_single_crystal_diffraction.exe" if single else "au_electron_diffraction.exe"
    fields = (replace(ENERGY, low=50), replace(DIVERGENCE, high=20 if single else 100),
              replace(EVENTS, default="100000", high=2147483647),
              number("film", "金膜厚度", "--film-thickness-nm", 5, 0.1, 100, "nm"),
              number("detector", "探测距离", "--detector-distance-mm", 500, 1 if single else 0.01, 1000000, "mm"))
    if single:
        fields += (Field("zone", "晶带轴", "--zone-axis", "001", choices=("001", "110", "111")),
                   number("tilt_x", "样品绕 X 倾角", "--tilt-x-mrad", 0, -50, 50, "mrad"),
                   number("tilt_y", "样品绕 Y 倾角", "--tilt-y-mrad", 0, -50, 50, "mrad"),
                   integer("grid", "每 σ 网格分段", "--divergence-grid-subdivisions", 1, 1, 4),
                   number("g_max", "倒易矢量截断", "--g-max-inv-a", 6, 1, 8, "Å⁻¹"))
        note = "单晶模型在入射角网格上插值衍射概率，以每个电子的实际入射方向计算出射方向。"
    else:
        fields += (number("ring_sigma", "衍射环展宽 σ", "--ring-sigma-mrad", "0.25", 0, 10, "mrad"),)
        note = "束流发散用于入射电子。衍射环展宽单独作用于散射后的角度。"
    fields += (number("width", "探测面宽度", "--detector-width-mm", 80, 0.001, 1000000, "mm"), ELECTRON_SEED)
    return Model(key, label, exe, (Mode("electron", label, fields, (), (output,), note=note),), "24", output)


MODELS = (
    Model("TungstenAuDiffraction", "钨靶–金晶体 X 射线衍射", "tungsten_au.exe",
          (tungsten_mode(), tungsten_mode(mono=True),
           white_mode("white", "白光劳厄 · 圆孔", APERTURE),
           white_mode("white-open", "白光劳厄 · 近靶", (
               number("gap", "钨靶后表面到金膜", "--laue-gap-um", 10, 10, 10000, "μm"),
           ), "--laue-no-aperture"),
           white_mode("white-capillary", "白光劳厄 · 毛细管聚焦", CAPILLARY, "--laue-capillary"),
           tungsten_mode(scan=True), tungsten_mode(mono=True, scan=True)),
          "10", ".", ("--no-shared-output",)),
    electron_model(True), electron_model(False),
)


def scan_info(values):
    start, end, step = (float(values[k]) for k in ("start", "end", "step"))
    divisions = (end - start) / step
    if divisions < 0 or divisions >= 10000:
        raise ValueError("扫描起点须小于或等于终点，并且最多 10,000 个角度。")
    count = math.floor(divisions + 1e-9) + 1
    nearest = min((start + index * step for index in range(count)), key=abs)
    return count, nearest


def launch_parameters(model, mode, raw, preview=None):
    values = {}
    for field in mode.fields:
        values[field.key] = None if preview is not None and field.key == "events" else field.read(raw[field.key])
    back = Decimal("5") + Decimal(values.get("target") or "20") / 1000
    if values.get("aperture_z") is not None and back + Decimal(values["aperture_z"]) > Decimal("47.5"):
        raise ValueError("光阑须位于第一块 Si 晶体之前，轴向位置 z 不得超过 47.5 mm。")
    if values.get("sample") is not None and back + Decimal(values["sample"]) < Decimal("103.5"):
        raise ValueError("金膜须位于第二块 Si 晶体下游，轴向位置 z 至少为 103.5 mm。")

    macro = None
    if mode.scan:
        scan_info(values)
        macro = "/xrd/scan/range {start} {end} {step}\n".format(**values)
        if preview is None:
            macro += f"/xrd/scan/events {values['events']}\n"
    args = list(mode.flags)
    for field in mode.fields:
        value = values[field.key]
        if field.flag and value is not None and not (mode.scan and field.key == "events"):
            args.extend((field.flag, value))
    if macro:
        args.extend(("--scan-macro", "rotation.mac"))
    args.extend(model.extra_flags)
    if preview is None:
        args.extend(("--output", model.output_target))
    else:
        values["preview_events"] = PREVIEW_EVENTS.read(preview)
        args.extend(("--vis", "--events", values["preview_events"]))
    return args, values, macro

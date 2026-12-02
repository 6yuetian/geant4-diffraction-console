"""Validate one closed STL mesh and prepare it for Geant4 placement."""
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
import math
import struct


LIMIT = 100_000
UNITS = {"mm": 1.0, "cm": 10.0, "m": 1000.0, "in": 25.4, "μm": 0.001}
MATERIALS = {
    "铝": "G4_Al", "铜": "G4_Cu", "铁": "G4_Fe", "不锈钢": "G4_STAINLESS-STEEL",
    "钨": "G4_W", "硅": "G4_Si", "金": "G4_Au", "真空参考件": "G4_Galactic",
}


def read_stl(source):
    with source.open("rb") as mesh:
        size = source.stat().st_size
        if size > 50_000_000:
            raise ValueError("STL 文件过大，请导出更粗的网格。")
        header = mesh.read(84)
        if len(header) == 84:
            count, = struct.unpack_from("<I", header, 80)
            if size == 84 + 50 * count:
                if count > LIMIT:
                    raise ValueError("三角面超过 100,000，请导出更粗的网格。")
                for facet in struct.iter_unpack("<12fH", mesh.read()):
                    yield tuple(tuple(facet[i:i+3]) for i in (3, 6, 9))
                return
        mesh.seek(0)
        facet = []
        for line in mesh:
            fields = line.lower().split()
            if fields[:1] == [b"vertex"]:
                if len(fields) != 4 or len(facet) >= 3:
                    raise ValueError("STL 的 vertex 行格式无效。")
                facet.append(tuple(map(float, fields[1:])))
            elif fields[:1] == [b"endfacet"]:
                if len(facet) != 3:
                    raise ValueError("STL 面片未完整定义三个顶点。")
                yield tuple(facet)
                facet = []
        if facet:
            raise ValueError("STL 的最后一个面片未闭合。")


def subtract(a, b):
    return tuple(x-y for x, y in zip(a, b))


def cross(a, b):
    return (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0])


@dataclass(frozen=True)
class CadPart:
    source: Path
    unit: str
    translation: tuple
    rotation: tuple
    material: str
    faces: tuple

    def record(self):
        return {"source": str(self.source), "unit": self.unit, "translation_mm": self.translation,
                "rotation_xyz_deg": self.rotation, "material": self.material, "facets": len(self.faces),
                "simulation_mesh": "cad_mesh.dat"}

    def write(self, target):
        with target.open("w", encoding="ascii", newline="\n") as mesh:
            setup = (*self.translation, *self.rotation)
            mesh.write(f"{len(self.faces)} {self.material} " + " ".join(format(x, ".17g") for x in setup) + "\n")
            for facet in self.faces:
                mesh.write(" ".join(format(x, ".17g") for point in facet for x in point) + "\n")


def import_part(source, unit, translation, rotation, material):
    source = Path(source).resolve()
    if source.suffix.lower() != ".stl":
        raise ValueError("请选择 STL。STEP 或 IGES 可先在 CAD 软件中导出为 STL。")
    xyz = tuple(float(value) for value in translation)
    angles = tuple(float(value) for value in rotation)
    if any(not math.isfinite(x) or abs(x) > 1e6 for x in xyz + angles):
        raise ValueError("平移和转角须为有限数值。")
    faces = []
    edge_counts = defaultdict(lambda: [0, 0])
    scale = UNITS[unit]
    anchor = None
    volumes = []
    for face in read_stl(source):
        if len(faces) == LIMIT:
            raise ValueError("三角面超过 100,000，请导出更粗的网格。")
        a, b, c = (tuple(x*scale for x in point) for point in face)
        if any(not math.isfinite(x) or abs(x) > 1e6 for point in (a, b, c) for x in point):
            raise ValueError("STL 含有无效坐标，或所选单位使模型尺寸过大。")
        normal = cross(subtract(b, a), subtract(c, a))
        if sum(x*x for x in normal) < 1e-32:
            raise ValueError("STL 包含退化三角面，请在 CAD 中修复网格。")
        for first, second in ((a, b), (b, c), (c, a)):
            if first < second:
                edge_counts[first, second][0] += 1
            else:
                edge_counts[second, first][1] += 1
        if anchor is None:
            anchor = a
        area = cross(subtract(b, anchor), subtract(c, anchor))
        volumes.append(sum(x*y for x, y in zip(subtract(a, anchor), area)))
        faces.append((a, b, c))
    if len(faces) < 4 or any(pair != [1, 1] for pair in edge_counts.values()):
        raise ValueError("STL 须为闭合实体，且相邻面的边与朝向一致。请修复孔洞或重叠面。")
    volume = math.fsum(volumes)
    if abs(volume) < 1e-18:
        raise ValueError("STL 的实体体积为零。")
    if volume < 0:
        faces = [(a, c, b) for a, b, c in faces]
    return CadPart(source, unit, xyz, angles, MATERIALS[material], tuple(faces))

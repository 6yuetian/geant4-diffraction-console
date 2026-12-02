"""LabTalk run -pyf entry point, executed by Origin's embedded Python."""
from pathlib import Path
from itertools import groupby
import json
import math
import sys
import traceback


COLORS = ("#245791", "#9A4C20", "#1E7C6A")
SPECTRUM = ("energy_keV", "After W", "After Si", "At Au detector")
SCAN = ("exposure_index", "rotation_deg", "sample_tilt_deg", "detector_2theta_deg",
        "weighted_photons_per_exposure", "photons_per_primary",
        "Au111_family_photons_per_primary", "Si333_channel_photons_per_primary")


def numeric(path, cols, skip=0):
    values = []
    with path.open(encoding="utf-8") as stream:
        for number, line in enumerate(stream, 1):
            if number <= skip or not line.strip() or line.lstrip().startswith("#"):
                continue
            row = tuple(map(float, line.split()))
            if len(row) != len(cols) or not all(map(math.isfinite, row)):
                raise ValueError("{}:{} has invalid numeric columns".format(path, number))
            values.append(row)
    return values


def worksheet(op, title, columns, values, source, roles=None, units=None):
    sheet = op.new_sheet("w", lname=title)
    sheet.get_book().comments = str(source)
    sheet.cols = len(columns)
    for index, column in enumerate(columns):
        sheet.from_list(index, list(values[index]) if values else [], lname=column,
                        axis=roles[index] if roles else "N", units=units[index] if units else "")
    return sheet


def raw(op, folder, name, title, cols, skip=0, roles=None, units=None):
    values = numeric(folder / name, cols, skip)
    return worksheet(op, title, cols, tuple(zip(*values)), folder / name, roles, units), values


def table_summary(op, folder, name):
    path = folder / name
    if not path.is_file():
        return
    pairs = [line.strip().split(None, 1) for line in path.read_text(encoding="utf-8").splitlines()
             if line.strip() and not line.lstrip().startswith("#")]
    pairs = [pair for pair in pairs if len(pair) == 2]
    worksheet(op, "Run summary", ("Key", "Value"), tuple(zip(*pairs)), path)


def xy(op, sheet, title, xlabel, ylabel, series, kind="l", colx=0):
    template = {"l": "line", "s": "scatter"}[kind]
    graph = op.new_graph(lname=title, template=template)
    layer = graph[0]
    for index, coly in enumerate(series):
        plot = layer.add_plot(sheet, coly=coly, colx=colx, type=kind)
        plot.color = COLORS[index % len(COLORS)]
        if kind == "s":
            plot.symbol_size = 3
    layer.axis("x").title = xlabel
    layer.axis("y").title = ylabel
    layer.rescale()
    if len(series) > 1:
        layer.lt_exec("legend -r;")
    return graph


def grid_map(op, key, grid, x_index, y_index, value_index, xlabel, ylabel, unit):
    if not grid:
        return None
    sorted_grid = sorted(grid, key=lambda row: (row[y_index], row[x_index]))
    x = sorted({row[x_index] for row in sorted_grid})
    y = sorted({row[y_index] for row in sorted_grid})
    if min(len(x), len(y)) < 2 or len(x) * len(y) != len(sorted_grid):
        return None
    for axis in (x, y):
        step = axis[1] - axis[0]
        if not all(math.isclose(b-a, step, rel_tol=1e-7, abs_tol=1e-10) for a, b in zip(axis, axis[1:])):
            return None
    if any(row[x_index] != x[i % len(x)] or row[y_index] != y[i // len(x)]
           for i, row in enumerate(sorted_grid)):
        return None
    maximum = max(row[value_index] for row in sorted_grid)
    exponent = math.floor(math.log10(maximum)) if maximum > 0 else 0
    factor = 10.0 ** exponent
    scaled = [[row[value_index] / factor for row in sorted_grid[start:start + len(x)]]
              for start in range(0, len(sorted_grid), len(x))]
    matrix = op.new_sheet("m", lname=key + " matrix")
    matrix.get_book().comments = "Unsmoothed pixel centres. Matrix Z is measured in 10^{} {}.".format(exponent, unit)
    matrix.shape = (len(y), len(x))
    matrix.depth = 1
    if not matrix.obj.MatrixObjects(0).SetData(scaled, 0, 0):
        raise RuntimeError("Could not set matrix values for " + key)
    matrix.set_label(0, r"10\+({}) {}".format(exponent, unit))
    matrix.xymap = (float(x[0]), float(x[-1]), float(y[0]), float(y[-1]))
    graph = op.new_graph(lname=key, template="Heat_Map.otpu")
    layer = graph[0]
    plot = layer.add_mplot(matrix, 0, type=105)
    zmax = maximum / factor if maximum > 0 else 1.0
    plot.zlevels = {"levels": [j * zmax / 8 for j in range(9)], "minors": 0}
    plot.colormap = "Viridis.pal"
    layer.axis("x").title = xlabel
    layer.axis("y").title = ylabel
    graph.comments = "Colour units: 10^{} {}. Raw intensities remain in the worksheet.".format(exponent, unit)
    return graph


def tungsten(op, folder):
    _, grid = raw(op, folder, "diffraction_pattern.dat", "Detector pixels",
                  ("x_mm", "y_mm", "Au111_photons_per_primary", "Au333_photons_per_primary"), roles="XYZZ")
    spectrum, _ = raw(op, folder, "spectrum.dat", "Photon spectrum", SPECTRUM, roles="XYYY",
                      units=("keV", "ph/e/bin", "ph/e/bin", "ph/e/bin"))
    raw(op, folder, "detector_hits.dat", "Weighted detector hits",
        ("event", "track", "order", "x_mm", "y_mm", "energy_keV", "angle_deg", "weight"), roles="NNNXYNNN")
    table_summary(op, folder, "summary.dat")
    graph = xy(op, spectrum, "Photon energy spectra", "Photon energy (keV)", "Photons / primary / bin", (1, 2, 3))
    mapping = grid_map(op, "Au(111) detector map", grid, 0, 1, 2,
                       "Detector X (mm)", "Detector Y (mm)", "ph/e/px")
    grid_map(op, "Au(333) detector map", grid, 0, 1, 3, "Detector X (mm)", "Detector Y (mm)", "ph/e/px")
    return mapping or graph


def laue(op, folder):
    _, grid = raw(op, folder, "laue_pattern.dat", "Laue detector pixels",
                  ("x_mm", "y_mm", "photons_per_primary_per_pixel"), roles="XYZ")
    hit = folder / "laue_hits.dat"
    if hit.is_file():
        with hit.open(encoding="utf-8") as stream:
            columns = stream.readline().lstrip("# ").split()
        raw(op, folder, hit.name, "Laue detector hits", columns)
    table_summary(op, folder, "laue_summary.dat")
    return grid_map(op, "White-beam Laue map", grid, 0, 1, 2,
                    "Detector X (mm)", "Detector Y (mm)", "ph/e/px")


def rotation(op, folder):
    _, values = raw(op, folder, "rotation_scan.dat", "Rotation bins", SCAN, roles="NXNXNYYY")
    if not values:
        raise ValueError("Rotation scan is empty")
    summed = []
    for _, group in groupby(sorted(values, key=lambda row: row[0]), key=lambda row: row[0]):
        batch = list(group)
        summed.append([batch[0][1], *(math.fsum(row[index] for row in batch) for index in (5, 6, 7))])
    integrated = worksheet(op, "Integrated rocking curves", ("Rotation", "Total", "Au {111}", "Si(333) channel"),
                           tuple(zip(*summed)), folder / "rotation_scan.dat", "XYYY",
                           ("deg", "ph/e", "ph/e", "ph/e"))
    graph = xy(op, integrated, "Rocking curves", "Sample rotation (deg)", "Photons / primary",
               (1, 2, 3), "s" if len(summed) == 1 else "l")
    grid_map(op, "Rotation-angle intensity map", values, 1, 3, 5,
             "Sample rotation (deg)", "Detector angle (deg)", "ph/e/bin")
    return graph


def electrons(op, folder, name):
    path = folder / name
    with path.open(encoding="utf-8") as stream:
        start = stream.readline().strip()
        columns = stream.readline().split()
    sheet, values = raw(op, folder, name, "Electron detector hits", columns, skip=2)
    sheet.get_book().comments = start
    flag, ix, iy = (columns.index(name) for name in ("diffracted", "x_mm", "y_mm"))
    position = [(row[ix], row[iy]) for row in values if row[flag] != 0]
    scatter = worksheet(op, "Diffracted electron positions", ("x_mm", "y_mm"), tuple(zip(*position)), path, "XY")
    radii = [math.hypot(x, y) for x, y in position]
    end = max(max(radii, default=1.0), 1e-3)
    width = end / 100
    counts = [0] * 100
    for radius in radii:
        counts[min(int(radius / width), 99)] += 1
    centres = [(index + 0.5) * width for index in range(100)]
    radial = worksheet(op, "Radial counts", ("Radius", "Counts"), (centres, counts),
                       path, "XY", ("mm", "electrons/bin"))
    profile = xy(op, radial, "Diffracted electron radial profile", "Radius (mm)", "Electrons / bin", (1,))
    if not position:
        profile.comments = "This run produced no diffracted detector hits."
        return profile
    mapping = xy(op, scatter, "Electron diffraction spots or rings", "Detector X (mm)", "Detector Y (mm)", (1,), "s")
    limit = max(1e-3, max(abs(value) for point in position for value in point)) * 1.08
    mapping[0].set_xlim(-limit, limit)
    mapping[0].set_ylim(-limit, limit)
    mapping[0].lt_exec("layer.unit=2; layer.width=layer.height;")
    return mapping


def export(job):
    import originpro as op

    folder = Path(job["source"])
    op.new(asksave=False)
    if (folder / "rotation_scan.dat").is_file():
        graph = rotation(op, folder)
    elif (folder / "laue_pattern.dat").is_file():
        graph = laue(op, folder)
    elif (folder / "diffraction_pattern.dat").is_file():
        graph = tungsten(op, folder)
    else:
        graph = electrons(op, folder, job["input_file"])
    if graph is not None:
        graph.activate()
    project = Path(job["project"])
    op.save(str(project))
    if not project.is_file() or project.stat().st_size == 0:
        raise OSError("Origin did not save " + str(project))
    return str(project)


if __name__ == "__main__":
    request = Path(sys.argv[1])
    verify = len(sys.argv) > 2 and sys.argv[2] == "verify"
    response = request.with_name("origin-verified.json" if verify else "origin-result.json")
    try:
        if verify:
            import originpro as op
            result = {"graphs": [graph.lname for graph in op.graph_list("p")]}
        else:
            result = {"project": export(json.loads(request.read_text(encoding="utf-8")))}
    except Exception:
        result = {"error": traceback.format_exc()}
    staging = response.with_suffix(".tmp")
    staging.write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")
    staging.replace(response)

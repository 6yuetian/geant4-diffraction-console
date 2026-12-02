"""Launch a separate Origin session for a single export."""
from pathlib import Path
from datetime import datetime
import os
import json
import re
import subprocess
import tempfile
import uuid


INPUTS = ("rotation_scan.dat", "laue_pattern.dat", "diffraction_pattern.dat",
          "au_single_crystal_hits.dat", "au_electron_hits.dat")
PS = Path(os.environ["SystemRoot"]) / "System32" / "WindowsPowerShell" / "v1.0" / "powershell.exe"


def open_origin_project(project):
    project = Path(project)
    if not project.is_file():
        raise FileNotFoundError(f"找不到 Origin 项目：{project}")
    worker = Path(__file__).with_name("origin_worker.ps1")
    result = subprocess.run([str(PS), "-NoProfile", "-NonInteractive", "-File", str(worker),
                             "-JobPath", str(project), "-ShowProject"],
                            creationflags=subprocess.CREATE_NO_WINDOW, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(result.stdout.strip() or "Origin 打开项目失败。")


def export_origin(source, destination):
    source, destination = Path(source).resolve(), Path(destination)
    available = [name for name in INPUTS if (source / name).is_file()]
    if len(available) != 1:
        raise ValueError("请选择一次包含完整 DAT 的结果目录，每次导入一种仿真结果。")
    destination.mkdir(parents=True, exist_ok=True)
    basename = re.sub(r'[<>:"/\\|?*]', "_", source.name).strip(". ")[:80] or "Geant4"
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    project = destination / f"{basename}_{timestamp}_{uuid.uuid4().hex[:5]}.opju"
    app = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="geant4-origin-") as temp:
        request = Path(temp) / "job.json"
        request.write_text(json.dumps({"source": str(source), "project": str(project),
                                      "input_file": available[0]}, ensure_ascii=False), encoding="utf-8")
        process = subprocess.run([str(PS), "-NoProfile", "-NonInteractive",
                                  "-File", str(app / "origin_worker.ps1"),
                                  "-ScriptPath", str(app / "origin_export.py"), "-JobPath", str(request)],
                                 creationflags=subprocess.CREATE_NO_WINDOW, stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
        if process.returncode != 0 or not project.is_file():
            result = request.with_name("origin-result.json")
            detail = json.loads(result.read_text(encoding="utf-8")).get("error") if result.is_file() else None
            raise RuntimeError(detail or process.stdout.strip() or "Origin 未生成项目。")
    return project, process.stdout.strip()

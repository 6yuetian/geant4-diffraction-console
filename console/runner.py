"""Windows 环境、独立运行目录和后台进程。"""
from dataclasses import dataclass
from datetime import datetime
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from threading import Thread

from model_config import launch_parameters
from physics_config import settings


DATA_OVERRIDES = (
    "G4ABLADATA", "G4CHANNELINGDATA", "G4ENSDFSTATEDATA", "G4INCLDATA",
    "G4LEDATA", "G4LEVELGAMMADATA", "G4NEUTRONHPDATA", "G4PARTICLEXSDATA",
    "G4PIIDATA", "G4RADIOACTIVEDATA", "G4REALSURFACEDATA", "G4SAIDXSDATA",
)
EXPOSURE = re.compile(r"^Exposure (\d+)/(\d+)")
PROGRESS = re.compile(r"^Progress ([\d.]+)%")


def now():
    return datetime.now().astimezone()


def read_config(path):
    if not path.is_file():
        raise FileNotFoundError("请将 console/paths.example.json 复制为 console/paths.json，并填写 Geant4 安装路径。")
    config = json.loads(path.read_text(encoding="utf-8-sig"))
    for key in ("project_root", "geant4_home", "default_results", "origin_results", "qt_bin", "qt_plugins"):
        if config.get(key):
            value = Path(os.path.expandvars(config[key])).expanduser()
            config[key] = str((path.parent / value).resolve())
    return config


def child_environment(config):
    root = Path(config["geant4_home"])
    dlls = root / "bin"
    datasets = root / "share" / "Geant4" / "data"
    if not (dlls / "G4global.dll").is_file():
        raise FileNotFoundError(f"找不到 Geant4 DLL：{dlls}")
    for name in config["required_datasets"]:
        if not (datasets / name).is_dir():
            raise FileNotFoundError(f"找不到 Geant4 数据集：{datasets / name}")
    env = os.environ.copy()
    for key in DATA_OVERRIDES:
        env.pop(key, None)
    env["GEANT4_DATA_DIR"] = str(datasets)
    extra_dlls = [str(dlls)]
    if config.get("qt_bin"):
        extra_dlls.append(config["qt_bin"])
    if config.get("qt_plugins"):
        env["QT_PLUGIN_PATH"] = config["qt_plugins"]
    env["PATH"] = os.pathsep.join((*extra_dlls, env.get("PATH", "")))
    return env


def parse_progress(line, exposure):
    match = EXPOSURE.match(line)
    if match:
        step, total = map(int, match.groups())
        return (step, total), 100 * (step - 1) / total, f"扫描 {step}/{total} 个角度"
    match = PROGRESS.match(line)
    if match:
        step, total = exposure
        stage = f"扫描 {step}/{total} 个角度" if total > 1 else None
        return exposure, (100 * (step - 1) + float(match[1])) / total, stage
    return exposure, None, None


@dataclass
class Run:
    folder: Path
    expected: tuple
    preview: bool
    parameters: dict
    process: subprocess.Popen | None = None
    temporary: tempfile.TemporaryDirectory | None = None
    stopping: bool = False

    def record(self, status, **details):
        if self.preview:
            return
        self.parameters.update(status=status, **details)
        path = self.folder / "parameters.json"
        temporary = path.with_suffix(".json.tmp")
        temporary.write_text(json.dumps(self.parameters, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        temporary.replace(path)

    def stop(self):
        if self.process is not None and self.process.poll() is None:
            self.stopping = True
            try:
                self.process.terminate()
            except OSError:
                if self.process.poll() is None:
                    self.stopping = False
                    raise
            return True
        return False


def capture(run, notify):
    process = run.process
    exposure = (1, 1)
    log = None
    problem = None
    try:
        if not run.preview:
            log = (run.folder / "run.log").open("a", encoding="utf-8", buffering=1)
        with process.stdout:
            for data in process.stdout:
                try:
                    line = data.decode("utf-8").rstrip()
                except UnicodeDecodeError:
                    line = data.decode("mbcs", errors="replace").rstrip()
                if log is not None:
                    log.write(line + "\n")
                notify("log", line)
                exposure, progress, stage = parse_progress(line, exposure)
                if progress is not None:
                    notify("progress", (progress, stage))
    except OSError as error:
        problem = str(error)
        if process.poll() is None:
            process.terminate()
    finally:
        code = process.wait()
        status = "stopped" if run.stopping else "failed" if code != 0 or problem else "completed"
        if status == "completed" and not run.preview:
            missing = [name for name in run.expected if not (run.folder / name).is_file()
                       or (run.folder / name).stat().st_size == 0]
            if missing:
                status, problem = "failed", "缺少输出文件：" + "、".join(missing)
        try:
            run.record(status, exit_code=code, ended_at=now().isoformat(), error=problem)
            if log is not None:
                log.write(f"\n[{status}] exit={code}\n")
        except OSError as error:
            status, problem = "failed", str(error)
        finally:
            if log is not None:
                log.close()
            if run.temporary is not None:
                run.temporary.cleanup()
            notify("finished", (status, code, problem))


def start_run(config, model, mode, raw, result_root, preview, notify, cad=None, physics=None):
    args, values, macro = launch_parameters(model, mode, raw, preview)
    physics_record = None
    if physics is not None:
        selection, physics_record, physics_flags = settings(model, physics)
        physics_record["label"] = selection.label
        args.extend(physics_flags)
    program = Path(config["project_root"]) / model.key / "build-win" / "Release" / model.executable
    if not program.is_file():
        raise FileNotFoundError(f"找不到模型的 Windows 程序：{program}")
    env = child_environment(config)
    temporary = None
    if preview is None:
        root = Path(result_root).expanduser()
        if not root.is_absolute():
            raise ValueError("请选择一个绝对结果路径。")
        root.mkdir(parents=True, exist_ok=True)
        prefix = now().strftime("%Y-%m-%d_%H%M%S_") + mode.key + "_"
        folder = Path(tempfile.mkdtemp(prefix=prefix, dir=root))
    else:
        temporary = tempfile.TemporaryDirectory(prefix="geant4-preview-")
        folder = Path(temporary.name)

    argv = [str(program), *args]
    if cad is not None:
        argv.extend(("--cad-mesh", "cad_mesh.dat"))
    parameters = {
        "model": model.key, "model_label": model.label, "mode": mode.key, "mode_label": mode.label,
        "started_at": now().isoformat(), "values": values,
        "fields": {field.key: {"label": field.label, "unit": field.unit, "input": raw[field.key]}
                   for field in mode.fields},
        "command": argv, "working_directory": str(folder), "geant4_data": env["GEANT4_DATA_DIR"],
        "expected_data": list(mode.outputs), "rotation_macro": "rotation.mac" if macro else None,
    }
    if physics_record is not None:
        parameters["physics"] = physics_record
    run = Run(folder, mode.outputs, preview is not None, parameters, temporary=temporary)
    try:
        if macro:
            (folder / "rotation.mac").write_text(macro, encoding="ascii", newline="\n")
        if cad is not None:
            run.parameters["cad"] = cad.record()
            cad.write(folder / "cad_mesh.dat")
        run.record("starting")
        if not run.preview:
            (folder / "run.log").write_text(subprocess.list2cmdline(argv) + "\n\n", encoding="utf-8")
        run.process = subprocess.Popen(argv, cwd=folder, env=env, stdin=subprocess.DEVNULL,
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                       creationflags=subprocess.CREATE_NO_WINDOW)
        run.record("running", pid=run.process.pid)
    except OSError as error:
        run.stop()
        if run.process is not None:
            run.process.communicate()
        run.record("failed", ended_at=now().isoformat(), error=str(error))
        if temporary is not None:
            temporary.cleanup()
        raise

    Thread(target=capture, args=(run, notify), daemon=True).start()
    return run

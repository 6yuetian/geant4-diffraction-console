"""Geant4 仿真控制台的主窗口。"""
import os
from pathlib import Path
import queue
import subprocess
from threading import Thread
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from cad_dialog import edit_cad
from model_config import MODELS, scan_info
from origin_bridge import export_origin, open_origin_project
from physics_config import read_profile, save_profile, settings
from physics_dialog import edit_physics
from runner import read_config, start_run


APP = Path(__file__).resolve().parent
BACKGROUND = "#eef2f6"
PANEL = "#ffffff"
INK = "#142638"
MUTED = "#53687c"
LINE = "#d4dee8"
BLUE = "#125d7a"
DARK = "#142b41"
TITLE = "Geant4 仿真控制台"
FONT = ("Microsoft YaHei UI", 10)


class Console:
    def __init__(self, root, config):
        self.root = root
        self.config = config
        self.run = None
        self.last_result = None
        self.last_completed = None
        self.origin_running = False
        self.origin_project = None
        self.cad_parts = {}
        self.closing = False
        self.notifications = queue.SimpleQueue()
        self.values = {}
        self.preview_values = {}
        self.form_values = {}
        self.model = self.mode = None
        root.title(TITLE)
        root.option_add("*Font", FONT)
        root.configure(bg=BACKGROUND)
        width, height = root.winfo_screenwidth(), root.winfo_screenheight()
        window_width = min(1120, width - 48)
        window_height = min(790, height - 100)
        root.geometry(f"{window_width}x{window_height}+{(width-window_width)//2}+{max(5,(height-window_height)//2-20)}")
        root.minsize(min(920, window_width), min(615, window_height))
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.configure_styles()
        self.build()
        self.model_box.current(0)
        self.select_model()
        self.root.after(80, self.poll)

    def configure_styles(self):
        style = ttk.Style()
        style.theme_use("clam")
        style.configure(".", font=FONT, background=PANEL, foreground=INK)
        style.configure("TButton", padding=(12, 8), bordercolor=LINE, background=PANEL)
        style.map("TButton", background=[("active", "#e9f2f7"), ("disabled", "#edf1f4")],
                  foreground=[("disabled", "#8291a0")])
        style.configure("Run.TButton", background=BLUE, foreground="white", bordercolor=BLUE)
        style.map("Run.TButton", background=[("active", "#0d4b65"), ("disabled", "#dce5ec")],
                  foreground=[("disabled", "#8291a0")])
        style.configure("TEntry", padding=(7, 5), fieldbackground="#f7f9fc", bordercolor=LINE)
        style.configure("TCombobox", padding=(7, 5), fieldbackground="#f7f9fc", bordercolor=LINE)
        style.map("TCombobox", fieldbackground=[("readonly", "#f7f9fc")], foreground=[("readonly", INK)])
        style.configure("Horizontal.TProgressbar", background="#2f8fa0", troughcolor="#dce7ef", bordercolor="#dce7ef")

    def label(self, parent, text="", *, fg=INK, bg=PANEL, size=10, bold=False, **options):
        return tk.Label(parent, text=text, fg=fg, bg=bg, font=("Microsoft YaHei UI", size, "bold" if bold else "normal"),
                        anchor="w", justify="left", **options)

    def build(self):
        self.root.columnconfigure(0, weight=1)
        self.root.rowconfigure(1, weight=1)
        header = tk.Frame(self.root, bg=DARK, padx=22, pady=13)
        header.grid(row=0, column=0, sticky="ew")
        self.label(header, TITLE, fg="white", bg=DARK, size=21, bold=True).pack(side="left")
        self.label(header, "Geant4 11.4.3  /  Windows OpenGL", fg="#bbd2e4", bg=DARK, size=10).pack(side="right")

        main = tk.Frame(self.root, bg=BACKGROUND, padx=15, pady=13)
        main.grid(row=1, column=0, sticky="nsew")
        main.rowconfigure(0, weight=1)
        main.columnconfigure(0, weight=10, minsize=440)
        main.columnconfigure(1, weight=11, minsize=370)

        left = tk.Frame(main, bg=PANEL, highlightbackground=LINE, highlightthickness=1)
        left.grid(row=0, column=0, sticky="nsew", padx=(0, 11))
        left.grid_columnconfigure(0, weight=1)
        left.grid_rowconfigure(1, weight=1)
        select = tk.Frame(left, bg=PANEL, padx=15, pady=12)
        select.grid(row=0, column=0, sticky="ew")
        select.columnconfigure(1, weight=1)
        self.label(select, "仿真模型", size=11, bold=True).grid(row=0, column=0, padx=(0, 12), sticky="w")
        self.model_box = ttk.Combobox(select, state="readonly", values=[model.label for model in MODELS])
        self.model_box.grid(row=0, column=1, sticky="ew")
        self.model_box.bind("<<ComboboxSelected>>", self.select_model)
        self.mode_label = self.label(select, "光路 / 模式", bold=True)
        self.mode_label.grid(row=1, column=0, sticky="w", pady=(8, 0))
        self.mode_box = ttk.Combobox(select, state="readonly")
        self.mode_box.grid(row=1, column=1, sticky="ew", pady=(8, 0))
        self.mode_box.bind("<<ComboboxSelected>>", self.select_mode)
        advanced = tk.Frame(select, bg=PANEL)
        advanced.grid(row=2, column=0, columnspan=2, sticky="ew", pady=(8, 0))
        ttk.Button(advanced, text="高级设置…", command=self.configure_physics).pack(side="left")
        self.physics_label = tk.StringVar(value="")
        self.label(advanced, fg=MUTED, size=9, textvariable=self.physics_label).pack(side="left", padx=(9, 0))

        fields = tk.Frame(left, bg=PANEL)
        fields.grid(row=1, column=0, sticky="nsew")
        fields.columnconfigure(0, weight=1)
        fields.rowconfigure(0, weight=1)
        self.canvas = tk.Canvas(fields, bg=PANEL, highlightthickness=0, borderwidth=0)
        self.canvas.grid(row=0, column=0, sticky="nsew")
        scroll = ttk.Scrollbar(fields, orient="vertical", command=self.canvas.yview)
        scroll.grid(row=0, column=1, sticky="ns")
        self.canvas.configure(yscrollcommand=scroll.set)
        self.form = tk.Frame(self.canvas, bg=PANEL, padx=15, pady=3)
        self.form_view = self.canvas.create_window((0, 0), window=self.form, anchor="nw")
        self.form.bind("<Configure>", lambda event: self.canvas.configure(scrollregion=self.canvas.bbox("all")))
        self.canvas.bind("<Configure>", lambda event: self.canvas.itemconfigure(self.form_view, width=event.width))
        self.root.bind("<MouseWheel>", self.scroll_form, add=True)
        self.form.columnconfigure(1, weight=1)
        self.form.columnconfigure(0, minsize=200)

        bottom = tk.Frame(left, bg=PANEL, padx=15, pady=12)
        bottom.grid(row=2, column=0, sticky="ew")
        bottom.columnconfigure(0, weight=1)
        self.label(bottom, "结果保存目录", bold=True).grid(row=0, column=0, columnspan=2, sticky="w", pady=(0, 5))
        self.result_root = tk.StringVar(value=self.config["default_results"])
        ttk.Entry(bottom, textvariable=self.result_root).grid(row=1, column=0, sticky="ew", padx=(0, 7))
        ttk.Button(bottom, text="选择…", command=self.choose_folder).grid(row=1, column=1, sticky="e")
        cad_row = tk.Frame(bottom, bg=PANEL)
        cad_row.grid(row=2, columnspan=2, sticky="ew", pady=(9, 0))
        ttk.Button(cad_row, text="导入 CAD 模型…", command=self.configure_cad).pack(side="left")
        self.cad_status = tk.StringVar(value="未加载 CAD")
        self.label(cad_row, fg=MUTED, size=9, textvariable=self.cad_status, wraplength=275).pack(side="left", padx=(9, 0))

        right = tk.Frame(main, bg=PANEL, highlightbackground=LINE, highlightthickness=1, padx=15, pady=12)
        right.grid(row=0, column=1, sticky="nsew")
        right.columnconfigure(0, weight=1)
        right.rowconfigure(3, weight=1)
        self.label(right, "运行日志", size=13, bold=True).grid(row=0, column=0, sticky="w")
        self.status = tk.StringVar(value="就绪")
        self.label(right, fg=MUTED, textvariable=self.status).grid(row=1, column=0, sticky="ew", pady=(9, 5))
        self.progress = tk.DoubleVar(value=0)
        ttk.Progressbar(right, variable=self.progress, maximum=100).grid(row=2, column=0, sticky="ew", pady=(0, 12))
        terminal = tk.Frame(right, bg=DARK)
        terminal.grid(row=3, column=0, sticky="nsew")
        terminal.columnconfigure(0, weight=1)
        terminal.rowconfigure(0, weight=1)
        self.log = tk.Text(terminal, height=1, width=1, bg=DARK, fg="#dce9f3", insertbackground="white",
                           font=("Consolas", 10), padx=11, pady=9, borderwidth=0, wrap="word", state="disabled")
        scrollbar = ttk.Scrollbar(terminal, orient="vertical", command=self.log.yview)
        self.log.configure(yscrollcommand=scrollbar.set)
        self.log.grid(row=0, column=0, sticky="nsew")
        scrollbar.grid(row=0, column=1, sticky="ns")
        self.hint = tk.StringVar(value="选择模型和参数，然后运行或预览。")
        self.label(right, fg=MUTED, size=9, textvariable=self.hint, wraplength=420).grid(
            row=4, column=0, sticky="ew", pady=(7, 0))
        self.open_origin_button = ttk.Button(right, text="打开 Origin 项目", command=self.open_origin)
        self.open_origin_button.grid(row=5, column=0, sticky="w", pady=(5, 0))
        self.open_origin_button.grid_remove()

        actions = tk.Frame(self.root, bg=PANEL, padx=17, pady=11)
        actions.grid(row=2, column=0, sticky="ew")
        actions.columnconfigure(4, weight=1)
        self.run_button = ttk.Button(actions, text="运行仿真", style="Run.TButton", command=lambda: self.start(False))
        self.run_button.grid(row=0, column=0, padx=(0, 7))
        self.preview_button = ttk.Button(actions, text="打开预览", command=lambda: self.start(True))
        self.preview_button.grid(row=0, column=1, padx=(0, 17))
        self.label(actions, "预览事件数", fg=MUTED).grid(row=0, column=2, padx=(0, 5))
        self.preview_events = tk.StringVar()
        self.preview_entry = ttk.Entry(actions, textvariable=self.preview_events, width=10)
        self.preview_entry.grid(row=0, column=3)
        self.stop_button = ttk.Button(actions, text="停止", command=self.stop, state="disabled")
        self.stop_button.grid(row=0, column=5, padx=(0, 7))
        ttk.Button(actions, text="打开结果目录", command=self.open_folder).grid(row=0, column=6)
        self.origin_button = ttk.Button(actions, text="导入 Origin", command=self.start_origin)
        self.origin_button.grid(row=0, column=7, padx=(7, 0))

    def scroll_form(self, event):
        widget = self.root.winfo_containing(event.x_root, event.y_root)
        if widget is not None and str(widget).startswith(str(self.canvas)):
            self.canvas.yview_scroll(-int(event.delta / 120), "units")

    def select_model(self, _event=None):
        if self.model is not None:
            self.preview_values[self.model.key] = self.preview_events.get()
        self.model = MODELS[self.model_box.current()]
        self.update_cad_status()
        self.preview_events.set(self.preview_values.get(self.model.key, self.model.preview_events))
        self.mode_box.configure(values=[mode.label for mode in self.model.modes])
        if len(self.model.modes) == 1:
            self.mode_box.grid_remove()
            self.mode_label.grid_remove()
        else:
            self.mode_box.grid()
            self.mode_label.grid()
        self.mode_box.current(0)
        self.select_mode()

    def select_mode(self, _event=None):
        self.mode = self.model.modes[self.mode_box.current()]
        self.refresh_physics_label()
        for widget in self.form.winfo_children():
            widget.destroy()
        profile = self.model.key, self.mode.key
        self.form_values = {}
        self.label(self.form, self.mode.note, fg=MUTED, size=9, wraplength=430).grid(
            row=0, column=0, columnspan=3, sticky="w", pady=(1, 9))
        self.scan_label = None
        for index, field in enumerate(self.mode.fields):
            row = index * 2 + 1
            self.label(self.form, field.label).grid(row=row, column=0, sticky="w", padx=(0, 6), pady=3)
            key = (*profile, field.key)
            if key not in self.values:
                self.values[key] = tk.StringVar(value=field.default)
                if field.key in ("start", "end", "step"):
                    self.values[key].trace_add("write", self.update_scan)
            variable = self.values[key]
            self.form_values[field.key] = variable
            if field.choices:
                edit = ttk.Combobox(self.form, textvariable=variable, values=field.choices, state="readonly", width=12)
            else:
                edit = ttk.Entry(self.form, textvariable=variable, width=12)
            edit.grid(row=row, column=1, sticky="ew")
            self.label(self.form, field.unit, fg=MUTED, size=9).grid(row=row, column=2, sticky="w", padx=(7, 0))
            if field.hint:
                self.label(self.form, field.hint, fg=MUTED, size=8).grid(row=row+1, column=1, columnspan=2, sticky="w")
            if field.key == "step":
                self.scan_label = self.label(self.form, fg=BLUE, size=9, bold=True)
                self.scan_label.grid(row=row+1, column=0, columnspan=3, sticky="w", pady=(2, 5))
        self.preview_entry.configure(state="disabled" if self.mode.scan else "normal")
        self.update_scan()
        self.canvas.yview_moveto(0)

    def update_scan(self, *_):
        if self.scan_label is None:
            return
        try:
            values = {field.key: field.read(self.form_values[field.key].get()) for field in self.mode.fields
                      if field.key in ("start", "end", "step")}
            count, nearest = scan_info(values)
            nearest = 0 if abs(nearest) < 1e-12 else nearest
            self.scan_label.configure(text=f"{count} 个角度  ·  静态预览 {nearest:g}°", fg=BLUE)
        except (ValueError, ZeroDivisionError) as error:
            self.scan_label.configure(text=str(error), fg="#a04337")

    def choose_folder(self):
        current = self.result_root.get()
        chosen = filedialog.askdirectory(parent=self.root, title="选择仿真结果的保存目录",
                                         initialdir=current if Path(current).is_dir() else self.config["project_root"])
        if chosen:
            self.result_root.set(os.path.normpath(chosen))

    def update_cad_status(self):
        part = self.cad_parts.get(self.model.key)
        self.cad_status.set(f"{part.source.name} · {len(part.faces)} 面" if part else "未加载 CAD")

    def configure_cad(self):
        def save(part):
            if part is None:
                self.cad_parts.pop(self.model.key, None)
            else:
                self.cad_parts[self.model.key] = part
            self.update_cad_status()

        edit_cad(self.root, self.cad_parts.get(self.model.key),
                 self.model.key == "TungstenAuDiffraction", save)

    def refresh_physics_label(self):
        try:
            selection, _, _ = settings(self.model, read_profile(APP, self.model, self.mode))
            self.physics_label.set(selection.label)
        except (OSError, ValueError):
            self.physics_label.set("请检查高级设置")

    def configure_physics(self):
        model, mode = self.model, self.mode
        try:
            saved = read_profile(APP, model, mode)
        except (OSError, ValueError) as error:
            messagebox.showwarning("无法读取高级设置", str(error) + "\n可应用默认值重新保存。", parent=self.root)
            saved = {}

        def apply(values):
            save_profile(APP, model, mode, values)
            self.refresh_physics_label()

        edit_physics(self.root, model, mode, saved, apply)

    def start_origin(self):
        if self.run is not None or self.origin_running:
            return
        folder = self.last_completed
        if folder is None:
            initial = Path(self.result_root.get())
            selected = filedialog.askdirectory(parent=self.root, title="选择含 Geant4 DAT 的结果目录",
                                               initialdir=str(initial) if initial.is_dir() else self.config["project_root"])
            if not selected:
                return
            folder = Path(selected)
        self.origin_running = True
        for button in (self.run_button, self.preview_button, self.origin_button):
            button.configure(state="disabled")
        self.status.set("Origin 正在导入并绘图")
        self.append(f"[Origin] 读取 {folder}")

        def commit():
            try:
                project, verification = export_origin(folder, self.config["origin_results"])
                outcome = (str(project), verification)
            except (OSError, ValueError, RuntimeError) as error:
                outcome = (None, str(error))
            self.notifications.put(("origin_done", outcome))

        Thread(target=commit, daemon=True).start()

    def append(self, line):
        self.log.configure(state="normal")
        self.log.insert("end", line + "\n")
        if int(self.log.index("end-1c").split(".")[0]) > 2200:
            self.log.delete("1.0", "401.0")
        self.log.see("end")
        self.log.configure(state="disabled")

    def start(self, preview):
        if self.run is not None:
            return
        raw = {key: variable.get() for key, variable in self.form_values.items()}
        count = ("1" if self.mode.scan else self.preview_events.get()) if preview else None
        try:
            run = start_run(self.config, self.model, self.mode, raw, self.result_root.get(), count,
                            lambda kind, value: self.notifications.put((kind, value)),
                            cad=self.cad_parts.get(self.model.key),
                            physics=read_profile(APP, self.model, self.mode))
        except (OSError, ValueError) as error:
            messagebox.showerror("无法启动仿真", str(error), parent=self.root)
            return
        self.run = run
        self.run_button.configure(state="disabled")
        self.preview_button.configure(state="disabled")
        self.origin_button.configure(state="disabled")
        self.stop_button.configure(state="normal")
        self.progress.set(0)
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")
        self.status.set("正在打开预览" if preview else "正在初始化仿真")
        if not preview:
            self.last_result = run.folder
            self.hint.set(str(run.folder))
        else:
            self.hint.set("预览窗口可交互旋转和缩放。点击「停止」退出预览。")
        self.append(subprocess.list2cmdline(run.parameters["command"]))

    def poll(self):
        for _ in range(180):
            try:
                kind, value = self.notifications.get_nowait()
            except queue.Empty:
                break
            if kind == "origin_viewed":
                self.open_origin_button.configure(state="normal")
                if value:
                    self.append(f"[Origin] {value}")
                continue
            if kind == "origin_done":
                project, detail = value
                self.origin_running = False
                if project:
                    self.origin_project = project
                    self.open_origin_button.grid()
                    self.status.set("Origin 项目已保存")
                    self.hint.set(project)
                    self.append(f"[Origin] 已保存 {project}\n{detail}")
                else:
                    self.status.set("Origin 导入失败")
                    self.append(f"[Origin] {detail}")
                if self.closing:
                    self.root.destroy()
                    return
                for button in (self.run_button, self.preview_button, self.origin_button):
                    button.configure(state="normal")
                continue
            if kind == "log":
                self.append(value)
                if self.run.preview and not self.run.stopping and value == "Preview ready.":
                    self.status.set("Geant4 预览运行中")
            elif kind == "progress":
                percent, stage = value
                self.progress.set(percent)
                if not self.run.stopping:
                    self.status.set(f"{stage or '运行中'}  ·  {percent:.1f}%")
            elif kind == "finished":
                status, code, problem = value
                label = {"completed": "预览已关闭" if self.run.preview else "仿真完成",
                         "stopped": "已停止", "failed": f"运行失败（退出码 {code}）"}[status]
                if status == "completed" and not self.run.preview:
                    self.progress.set(100)
                    self.last_completed = self.run.folder
                self.status.set(label)
                self.append(f"[{label}]" + (f" {problem}" if problem else ""))
                self.run = None
                if self.closing:
                    self.root.destroy()
                    return
                self.run_button.configure(state="normal")
                self.preview_button.configure(state="normal")
                self.origin_button.configure(state="normal")
                self.stop_button.configure(state="disabled")
        self.root.after(80, self.poll)

    def stop(self):
        if self.run is not None:
            try:
                if self.run.stop():
                    self.status.set("正在停止")
                    self.stop_button.configure(state="disabled")
            except OSError as error:
                self.closing = False
                messagebox.showerror("停止失败", str(error), parent=self.root)

    def open_folder(self):
        try:
            folder = self.last_result or Path(self.result_root.get()).expanduser()
            if not folder.is_absolute():
                raise ValueError("请选择一个绝对结果路径。")
            folder.mkdir(parents=True, exist_ok=True)
            os.startfile(folder)
        except (OSError, ValueError) as error:
            messagebox.showerror("无法打开结果目录", str(error), parent=self.root)

    def open_origin(self):
        self.open_origin_button.configure(state="disabled")
        project = self.origin_project

        def show():
            error = None
            try:
                open_origin_project(project)
            except (OSError, RuntimeError) as failure:
                error = str(failure)
            self.notifications.put(("origin_viewed", error))

        Thread(target=show, daemon=True).start()

    def close(self):
        if self.origin_running:
            self.closing = True
            self.status.set("Origin 导入完成后关闭")
        elif self.run is None:
            self.root.destroy()
        else:
            self.closing = True
            self.stop()


def main():
    root = tk.Tk()
    try:
        config = read_config(APP / "paths.json")
        Console(root, config)
    except (OSError, ValueError, KeyError) as error:
        root.withdraw()
        messagebox.showerror(TITLE, str(error), parent=root)
        root.destroy()
        return
    root.mainloop()


if __name__ == "__main__":
    main()

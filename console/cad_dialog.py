"""CAD file selection and placement controls."""
from pathlib import Path
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from cad_import import MATERIALS, UNITS, import_part


def edit_cad(parent, current, tungsten, apply):
    dialog = tk.Toplevel(parent)
    dialog.title("导入 CAD 模型")
    dialog.transient(parent)
    dialog.resizable(False, False)
    dialog.grab_set()
    body = ttk.Frame(dialog, padding=16)
    body.grid(sticky="nsew")
    body.columnconfigure(1, weight=1)
    ttk.Label(body, text="选择一个闭合的 STL 实体。STEP / IGES 请先导出为 STL。",
              wraplength=470).grid(row=0, columnspan=4, sticky="w", pady=(0, 9))
    path = tk.StringVar(dialog, str(current.source) if current else "")

    def choose():
        selected = filedialog.askopenfilename(parent=dialog, title="选择闭合 STL",
                                              filetypes=(("STL 模型", "*.stl"),))
        if selected:
            path.set(str(Path(selected)))

    ttk.Label(body, text="STL 文件").grid(row=1, column=0, sticky="w")
    ttk.Entry(body, textvariable=path, width=36, state="readonly").grid(row=1, column=1, columnspan=2, sticky="ew")
    ttk.Button(body, text="选择…", command=choose).grid(row=1, column=3, padx=(7, 0))
    unit = tk.StringVar(dialog, current.unit if current else "mm")
    selected_material = next((label for label, tag in MATERIALS.items() if current and current.material == tag), "铝")
    material = tk.StringVar(dialog, selected_material)
    for row, title, variable, values in ((2, "STL 长度单位", unit, tuple(UNITS)),
                                         (3, "部件材料", material, tuple(MATERIALS))):
        ttk.Label(body, text=title).grid(row=row, column=0, sticky="w", pady=(7, 0), padx=(0, 11))
        ttk.Combobox(body, textvariable=variable, values=values, state="readonly", width=16).grid(
            row=row, column=1, sticky="w", pady=(7, 0))
    translate = current.translation if current else (0, 0, 0)
    rotate = current.rotation if current else (0, 0, 0)
    fields = []
    for row, title, defaults in ((4, "平移 X / Y / Z (mm)", translate), (5, "转角 X / Y / Z (°)", rotate)):
        ttk.Label(body, text=title).grid(row=row, column=0, sticky="w", pady=(7, 0), padx=(0, 11))
        group = [tk.StringVar(dialog, format(value, "g")) for value in defaults]
        for index, variable in enumerate(group, 1):
            ttk.Entry(body, textvariable=variable, width=9).grid(row=row, column=index, sticky="w", pady=(7, 0))
        fields.append(group)
    detail = ("坐标采用钨靶输运段的实验室坐标。部件须位于世界体积内并避开钨靶和交接面。"
              if tungsten else "部件加入 Geant4 几何。当前电子衍射模型的材料相互作用仍采用原快模拟方案。")
    ttk.Label(body, text=detail, wraplength=470, foreground="#53687c").grid(
        row=6, columnspan=4, sticky="w", pady=(9, 12))

    def update():
        try:
            if not path.get():
                raise ValueError("请先选择 STL 文件。")
            values = [[variable.get() for variable in group] for group in fields]
            part = import_part(path.get(), unit.get(), *values, material.get())
        except (OSError, ValueError) as error:
            messagebox.showerror("无法导入 CAD", str(error), parent=dialog)
            return
        apply(part)
        dialog.destroy()

    def remove():
        apply(None)
        dialog.destroy()

    if current is not None:
        ttk.Button(body, text="移除部件", command=remove).grid(row=7, column=0, sticky="w")
    ttk.Button(body, text="取消", command=dialog.destroy).grid(row=7, column=2, sticky="e")
    ttk.Button(body, text="应用", style="Run.TButton", command=update).grid(row=7, column=3, sticky="e", padx=(7, 0))
    dialog.update_idletasks()
    x = parent.winfo_rootx() + (parent.winfo_width() - dialog.winfo_reqwidth()) // 2
    y = parent.winfo_rooty() + (parent.winfo_height() - dialog.winfo_reqheight()) // 2
    dialog.geometry(f"+{max(0, x)}+{max(0, y)}")
    dialog.wait_window()

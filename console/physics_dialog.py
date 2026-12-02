"""Advanced physics settings for the active model and optical mode."""
import tkinter as tk
from tkinter import messagebox, ttk

from physics_config import ELECTROMAGNETIC, EM_ONLY, TRACKING, applicability, available_models, settings


def edit_physics(parent, model, mode, saved, apply):
    dialog = tk.Toplevel(parent)
    dialog.title("高级设置 · 物理模型与截断")
    dialog.transient(parent)
    dialog.resizable(False, False)
    dialog.grab_set()
    body = ttk.Frame(dialog, padding=(18, 13))
    body.grid(sticky="nsew")
    body.columnconfigure(1, weight=1)
    title = f"{model.label}  /  {mode.label}" if model.label != mode.label else model.label
    ttk.Label(body, text=title, foreground="#53687c").grid(row=0, column=0, columnspan=4, sticky="w")
    choices = {choice.label: choice for choice in available_models(model)}
    default = next(iter(choices))
    selection = next((name for name, choice in choices.items() if choice.key == saved.get("model")), default)
    model_name = tk.StringVar(dialog, selection)
    ttk.Label(body, text="底层物理模型").grid(row=1, column=0, sticky="w", pady=(7, 0))
    selector = ttk.Combobox(body, textvariable=model_name, values=tuple(choices), state="readonly", width=39)
    selector.grid(row=1, column=1, columnspan=3, sticky="ew", padx=(9, 0), pady=(7, 0))
    description = tk.StringVar(dialog)
    ttk.Label(body, textvariable=description, wraplength=558, foreground="#125d7a",
              justify="left", padding=(0, 5)).grid(row=2, column=0, columnspan=4, sticky="w")

    identifiers = {}
    row = 3
    for heading, fields in (("跟踪限制", TRACKING), ("电磁产生与能损", ELECTROMAGNETIC)):
        ttk.Separator(body, orient="horizontal").grid(row=row, column=0, columnspan=4, sticky="ew", pady=(7, 4))
        row += 1
        ttk.Label(body, text=heading, foreground="#125d7a").grid(row=row, column=0, columnspan=4, sticky="w")
        row += 1
        for item in fields:
            value = saved.get(item.key)
            variable = tk.StringVar(dialog, "" if value is None else str(value))
            ttk.Label(body, text=item.label).grid(row=row, column=0, sticky="w", padx=(0, 9))
            entry = ttk.Entry(body, textvariable=variable, width=12)
            entry.grid(row=row, column=1, sticky="w")
            ttk.Label(body, text=item.unit).grid(row=row, column=2, sticky="w", padx=(6, 7))
            ttk.Label(body, text=item.hint, wraplength=280, justify="left",
                      foreground="#53687c").grid(row=row, column=3, sticky="w", pady=3)
            identifiers[item.key] = variable, entry
            row += 1

    def refresh(_event=None):
        choice = choices[model_name.get()]
        description.set(applicability(model, choice))
        for key, (_, entry) in identifiers.items():
            entry.configure(state="disabled" if choice.key == "fast" and key in EM_ONLY else "normal")

    def restore():
        model_name.set(default)
        for variable, _ in identifiers.values():
            variable.set("")
        refresh()

    def commit():
        try:
            raw = {key: variable.get() for key, (variable, _) in identifiers.items()}
            raw["model"] = choices[model_name.get()].key
            _, normalized, _ = settings(model, raw)
            apply(normalized)
        except (OSError, ValueError) as error:
            messagebox.showerror("无法保存高级设置", str(error), parent=dialog)
            return
        dialog.destroy()

    actions = ttk.Frame(body)
    actions.grid(row=row, column=0, columnspan=4, sticky="ew", pady=(12, 0))
    ttk.Button(actions, text="恢复默认", command=restore).pack(side="left")
    ttk.Button(actions, text="应用", style="Run.TButton", command=commit).pack(side="right")
    ttk.Button(actions, text="取消", command=dialog.destroy).pack(side="right", padx=(0, 7))
    selector.bind("<<ComboboxSelected>>", refresh)
    refresh()
    dialog.update_idletasks()
    x = parent.winfo_rootx() + (parent.winfo_width() - dialog.winfo_reqwidth()) // 2
    y = parent.winfo_rooty() + (parent.winfo_height() - dialog.winfo_reqheight()) // 2
    dialog.geometry(f"+{max(0, x)}+{max(0, y)}")
    dialog.wait_window()

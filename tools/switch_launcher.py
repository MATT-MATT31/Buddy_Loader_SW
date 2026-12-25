#!/usr/bin/env python3
"""
Switch Buddy — All-in-One Launcher & Porting Hub (zero-dependency tkinter GUI).
Inspired by FullDex's single-window library workflow: drop your own unencrypted
.nso files into the `games/` folder, pick your phone preset (defaults to
Tecno Pova 7 / Helio G100 / Mali-G57), and click one button to port, check, or
export static C code.

Run with:
    python3 tools/switch_launcher.py
"""
import os
import shutil
import sys
import subprocess
import threading
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, scrolledtext, ttk

ROOT_DIR = Path(__file__).resolve().parent.parent
GAMES_DIR = ROOT_DIR / "games"
EXPORTS_DIR = ROOT_DIR / "exports"
LOADER_BIN = ROOT_DIR / ("switch_loader.exe" if os.name == "nt" else "switch_loader")
STATIC_SCRIPT = ROOT_DIR / "tools" / "static_recomp_c.py"

PRESET_LABELS = {
    "Tecno Pova 7 (Helio G100 / Mali-G57 • 540p @ 30fps)": "helio-g100",
    "Standard Handheld (720p @ 60fps)": "default",
    "Flagship Snapdragon / Adreno (720p @ 60fps)": "adreno",
}


class AllInOneLauncher(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        self.title("Switch Buddy — All-in-One Launcher & Recompiler")
        self.geometry("820x620")
        self.minsize(680, 520)
        self.configure(bg="#f0f7ff")

        GAMES_DIR.mkdir(parents=True, exist_ok=True)
        EXPORTS_DIR.mkdir(parents=True, exist_ok=True)

        self.preset_choice = tk.StringVar(value=next(iter(PRESET_LABELS)))
        self.status_var = tk.StringVar(value="Welcome! Add a game or tap Run Demo Self-Test.")
        self._busy = False
        self._game_paths: list[Path] = []

        self._build_ui()
        self._refresh_library()

    def _build_ui(self) -> None:
        style = ttk.Style(self)
        if "clam" in style.theme_names():
            style.theme_use("clam")
        style.configure("TCombobox", padding=6, font=("Segoe UI", 10))
        style.configure("TProgressbar", thickness=12, troughcolor="#dce9f9", background="#00b8d4")

        # Top header bar
        hdr = tk.Frame(self, bg="#ffffff", highlightbackground="#d8e6f8", highlightthickness=1)
        hdr.pack(fill="x")
        title_box = tk.Frame(hdr, bg="#ffffff", padx=18, pady=12)
        title_box.pack(side="left")
        tk.Label(
            title_box, text="Switch Buddy", font=("Segoe UI", 19, "bold"),
            fg="#ff4554", bg="#ffffff"
        ).pack(side="left")
        tk.Label(
            title_box, text="  All-in-One Launcher & Recompiler",
            font=("Segoe UI", 12, "bold"), fg="#008fa6", bg="#ffffff"
        ).pack(side="left", pady=(4, 0))

        preset_box = tk.Frame(hdr, bg="#ffffff", padx=18, pady=10)
        preset_box.pack(side="right")
        tk.Label(
            preset_box, text="Phone Preset:", font=("Segoe UI", 9, "bold"),
            fg="#5a6c85", bg="#ffffff"
        ).pack(side="left", padx=(0, 8))
        ttk.Combobox(
            preset_box, textvariable=self.preset_choice,
            values=list(PRESET_LABELS.keys()), state="readonly", width=36
        ).pack(side="left")

        # Main split area: Library (left) + Actions/Log (right)
        body = tk.Frame(self, bg="#f0f7ff", padx=16, pady=12)
        body.pack(fill="both", expand=True)

        # Left: Game Library
        lib_card = tk.Frame(body, bg="#ffffff", highlightbackground="#d8e6f8", highlightthickness=2, width=270)
        lib_card.pack(side="left", fill="y", padx=(0, 12))
        lib_card.pack_propagate(False)

        tk.Label(
            lib_card, text="Your Game Library", font=("Segoe UI", 11, "bold"),
            fg="#182538", bg="#ffffff"
        ).pack(anchor="w", padx=12, pady=(12, 2))
        tk.Label(
            lib_card, text="Drop .nso files into the games/ folder",
            font=("Segoe UI", 8), fg="#5a6c85", bg="#ffffff"
        ).pack(anchor="w", padx=12, pady=(0, 8))

        self.listbox = tk.Listbox(
            lib_card, font=("Segoe UI", 10), bg="#f8fbff", fg="#182538",
            selectbackground="#00b8d4", selectforeground="#ffffff",
            relief="solid", bd=1, activestyle="none"
        )
        self.listbox.pack(fill="both", expand=True, padx=12, pady=(0, 8))

        tk.Button(
            lib_card, text="+ Add Game (.nso)", command=self._add_game,
            bg="#00b8d4", fg="#ffffff", font=("Segoe UI", 10, "bold"),
            relief="flat", pady=8, cursor="hand2"
        ).pack(fill="x", padx=12, pady=(0, 6))
        tk.Button(
            lib_card, text="Refresh Library", command=self._refresh_library,
            bg="#edf4fc", fg="#182538", font=("Segoe UI", 9, "bold"),
            relief="flat", pady=6, cursor="hand2"
        ).pack(fill="x", padx=12, pady=(0, 12))

        # Right: Actions + Console
        right = tk.Frame(body, bg="#f0f7ff")
        right.pack(side="right", fill="both", expand=True)

        action_card = tk.Frame(right, bg="#ffffff", highlightbackground="#d8e6f8", highlightthickness=2)
        action_card.pack(fill="x", pady=(0, 10))
        tk.Label(
            action_card, text="One-Click Actions", font=("Segoe UI", 11, "bold"),
            fg="#182538", bg="#ffffff"
        ).pack(anchor="w", padx=14, pady=(12, 6))

        btn_row = tk.Frame(action_card, bg="#ffffff")
        btn_row.pack(fill="x", padx=14, pady=(0, 10))

        self.btn_port = tk.Button(
            btn_row, text="Run & Port Selected", command=self._on_run_selected,
            bg="#ff4554", fg="#ffffff", font=("Segoe UI", 10, "bold"),
            relief="flat", padx=14, pady=10, cursor="hand2"
        )
        self.btn_port.pack(side="left", fill="x", expand=True, padx=(0, 6))

        self.btn_static = tk.Button(
            btn_row, text="Export Static C (.c)", command=self._on_export_static_c,
            bg="#6366f1", fg="#ffffff", font=("Segoe UI", 10, "bold"),
            relief="flat", padx=14, pady=10, cursor="hand2"
        )
        self.btn_static.pack(side="left", fill="x", expand=True, padx=(0, 6))

        self.btn_demo = tk.Button(
            btn_row, text="Run Demo Self-Test", command=self._on_run_demo,
            bg="#16a34a", fg="#ffffff", font=("Segoe UI", 10, "bold"),
            relief="flat", padx=14, pady=10, cursor="hand2"
        )
        self.btn_demo.pack(side="left", fill="x", expand=True)

        util_row = tk.Frame(action_card, bg="#ffffff")
        util_row.pack(fill="x", padx=14, pady=(0, 12))
        tk.Button(
            util_row, text="Check Installed Tools", command=self._on_check_tools,
            bg="#edf4fc", fg="#182538", font=("Segoe UI", 9, "bold"),
            relief="flat", padx=10, pady=5, cursor="hand2"
        ).pack(side="left", padx=(0, 6))
        tk.Button(
            util_row, text="Save Log...", command=self._save_log,
            bg="#edf4fc", fg="#182538", font=("Segoe UI", 9, "bold"),
            relief="flat", padx=10, pady=5, cursor="hand2"
        ).pack(side="left", padx=(0, 6))
        tk.Button(
            util_row, text="Clear Log", command=lambda: self.log.delete("1.0", "end"),
            bg="#edf4fc", fg="#182538", font=("Segoe UI", 9, "bold"),
            relief="flat", padx=10, pady=5, cursor="hand2"
        ).pack(side="right")

        self.progress = ttk.Progressbar(right, mode="indeterminate")
        self.progress.pack(fill="x")
        tk.Label(
            right, textvariable=self.status_var, font=("Segoe UI", 9, "bold"),
            fg="#5a6c85", bg="#f0f7ff"
        ).pack(anchor="w", pady=(3, 6))

        self.log = scrolledtext.ScrolledText(
            right, font=("Consolas", 9), bg="#0f172a", fg="#e2e8f0",
            insertbackground="#ffffff", relief="flat", wrap="word"
        )
        self.log.pack(fill="both", expand=True)
        self._append_log("Switch Buddy All-in-One Launcher ready!\n")
        self._append_log(f"Library folder: {GAMES_DIR}\n")

    def _append_log(self, text: str) -> None:
        self.log.insert("end", text)
        self.log.see("end")

    def _set_busy(self, busy: bool, status: str) -> None:
        self._busy = busy
        st = "disabled" if busy else "normal"
        self.btn_port.configure(state=st)
        self.btn_static.configure(state=st)
        self.btn_demo.configure(state=st)
        self.status_var.set(status)
        if busy:
            self.progress.start(12)
        else:
            self.progress.stop()

    def _refresh_library(self) -> None:
        self._game_paths = sorted(GAMES_DIR.glob("*.nso"))
        self.listbox.delete(0, "end")
        if not self._game_paths:
            self.listbox.insert("end", "(No games yet — click + Add Game)")
        else:
            for p in self._game_paths:
                size_kb = p.stat().st_size / 1024.0
                self.listbox.insert("end", f"{p.name}  ({size_kb:.0f} KB)")

    def _get_selected_game(self) -> Path | None:
        sel = self.listbox.curselection()
        if not sel or not self._game_paths:
            return None
        idx = sel[0]
        return self._game_paths[idx] if idx < len(self._game_paths) else None

    def _add_game(self) -> None:
        src = filedialog.askopenfilename(
            title="Pick an unencrypted Switch NSO file",
            filetypes=[("Switch NSO files", "*.nso"), ("All files", "*.*")],
        )
        if not src:
            return
        src_path = Path(src)
        dest = GAMES_DIR / src_path.name
        try:
            if src_path.resolve() != dest.resolve():
                shutil.copy2(src_path, dest)
            self._refresh_library()
            self._append_log(f"[Library] Added {dest.name}\n")
            self.status_var.set(f"Added {dest.name} to games/!")
        except Exception as exc:
            messagebox.showerror("Copy Failed", str(exc))

    def _on_check_tools(self) -> None:
        self._append_log("\n=== Tool Check ===\n")
        for tool in ("g++", "clang++", "cmake", "python3"):
            found = shutil.which(tool)
            self._append_log(f"  {tool:18s}: {'OK (' + found + ')' if found else 'MISSING'}\n")
        ndk = os.environ.get("ANDROID_NDK_HOME")
        self._append_log(f"  {'ANDROID_NDK_HOME':18s}: {'OK (' + ndk + ')' if ndk else 'MISSING'}\n")

    def _save_log(self) -> None:
        path = filedialog.asksaveasfilename(
            defaultextension=".txt",
            initialfile="switch_buddy_launcher_log.txt",
            filetypes=[("Text files", "*.txt")],
        )
        if path:
            Path(path).write_text(self.log.get("1.0", "end"), encoding="utf-8")
            self.status_var.set(f"Saved {Path(path).name}")

    def _on_run_selected(self) -> None:
        if self._busy:
            return
        game = self._get_selected_game()
        if not game:
            messagebox.showinfo("Select a Game", "Add and select a .nso file from the library list, or tap Run Demo Self-Test.")
            return
        self._run_loader_async(str(game))

    def _on_run_demo(self) -> None:
        if self._busy:
            return
        self._run_loader_async("--self-test")

    def _on_export_static_c(self) -> None:
        if self._busy:
            return
        game = self._get_selected_game()
        self._set_busy(True, "Exporting static C...")
        threading.Thread(target=self._export_static_bg, args=(game,), daemon=True).start()

    def _export_static_bg(self, game: Path | None) -> None:
        def emit(msg: str) -> None:
            self.after(0, self._append_log, msg)

        try:
            if game is None:
                cmd = [sys.executable, str(STATIC_SCRIPT), "--self-test"]
                emit("\n[Static Recomp] Running demo AArch64 -> C export...\n")
            else:
                out_c = EXPORTS_DIR / f"{game.stem}_recomp.c"
                cmd = [sys.executable, str(STATIC_SCRIPT), str(game), str(out_c)]
                emit(f"\n[Static Recomp] Exporting {game.name} -> {out_c.name}...\n")
            proc = subprocess.run(cmd, capture_output=True, text=True, cwd=str(ROOT_DIR))
            if proc.stdout:
                emit(proc.stdout)
            if proc.stderr:
                emit(proc.stderr)
            self.after(0, self._set_busy, False,
                       "Static C export complete!" if proc.returncode == 0 else f"Exited {proc.returncode}")
        except Exception as exc:
            emit(f"[ERROR] {exc}\n")
            self.after(0, self._set_busy, False, "Static export failed.")

    def _run_loader_async(self, target_arg: str) -> None:
        preset_flag = PRESET_LABELS[self.preset_choice.get()]
        self._set_busy(True, "Running switch_loader...")
        threading.Thread(target=self._run_loader_bg, args=(preset_flag, target_arg), daemon=True).start()

    def _run_loader_bg(self, preset_flag: str, target_arg: str) -> None:
        def emit(msg: str) -> None:
            self.after(0, self._append_log, msg)

        try:
            if not LOADER_BIN.exists():
                compiler = shutil.which("g++") or shutil.which("clang++")
                if not compiler:
                    emit("\n[ERROR] No C++ compiler (g++ or clang++) found.\n")
                    self.after(0, self._set_busy, False, "Missing C++ compiler.")
                    return
                emit(f"\n[Build] Auto-compiling switch_loader with {Path(compiler).name}...\n")
                src_files = sorted(str(p) for p in (ROOT_DIR / "src").glob("*.cpp"))
                build = subprocess.run(
                    [compiler, "-std=c++20", "-O2", "-pthread", "-I" + str(ROOT_DIR / "src"),
                     *src_files, "-o", str(LOADER_BIN)],
                    capture_output=True, text=True, cwd=str(ROOT_DIR)
                )
                if build.returncode != 0:
                    emit(build.stderr + "\n[Build FAILED]\n")
                    self.after(0, self._set_busy, False, "Build failed.")
                    return
                emit("[Build] Ready!\n")

            cmd = [str(LOADER_BIN), f"--preset={preset_flag}", target_arg]
            emit(f"\n$ {' '.join(cmd)}\n")
            proc = subprocess.run(cmd, capture_output=True, text=True, cwd=str(ROOT_DIR))
            if proc.stdout:
                emit(proc.stdout)
            if proc.stderr:
                emit(proc.stderr)
            self.after(0, self._set_busy, False,
                       "All done!" if proc.returncode == 0 else f"Exited with code {proc.returncode}.")
        except Exception as exc:
            emit(f"\n[ERROR] {exc}\n")
            self.after(0, self._set_busy, False, "Error occurred.")


def main() -> None:
    app = AllInOneLauncher()
    app.mainloop()


if __name__ == "__main__":
    main()

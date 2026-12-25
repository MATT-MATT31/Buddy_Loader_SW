#!/usr/bin/env python3
"""
Switch Buddy Desktop GUI (zero-dependency tkinter launcher).
Lets you build and execute switch_loader with one click—no terminal commands needed.
Run with:
    python3 tools/switch_gui.py
"""
import os
import shutil
import subprocess
import threading
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, scrolledtext, ttk

ROOT_DIR = Path(__file__).resolve().parent.parent
LOADER_BIN = ROOT_DIR / ("switch_loader.exe" if os.name == "nt" else "switch_loader")

PRESET_LABELS = {
    "Tecno Pova 7 (Helio G100 / Mali-G57 • 540p @ 30fps)": "helio-g100",
    "Standard Handheld (720p @ 60fps)": "default",
    "Flagship Snapdragon / Adreno (720p @ 60fps)": "adreno",
}


class SwitchBuddyApp(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        self.title("Switch Buddy — Easy Android Loader")
        self.geometry("680x560")
        self.minsize(560, 480)
        self.configure(bg="#f0f7ff")

        self.selected_file = tk.StringVar(value="")
        self.preset_choice = tk.StringVar(value=next(iter(PRESET_LABELS)))
        self.status_var = tk.StringVar(value="Ready! Pick a file or click Run Self-Test.")
        self._busy = False

        self._build_ui()

    def _build_ui(self) -> None:
        style = ttk.Style(self)
        if "clam" in style.theme_names():
            style.theme_use("clam")
        style.configure("TCombobox", padding=6, font=("Segoe UI", 10))
        style.configure("TProgressbar", thickness=14, troughcolor="#dce9f9", background="#00b8d4")

        # Header
        hdr = tk.Frame(self, bg="#f0f7ff", pady=14)
        hdr.pack(fill="x", padx=20)
        tk.Label(
            hdr,
            text="Switch Buddy",
            font=("Segoe UI", 22, "bold"),
            fg="#ff4554",
            bg="#f0f7ff",
        ).pack(side="left")
        tk.Label(
            hdr,
            text="  Easy Android Loader",
            font=("Segoe UI", 14, "bold"),
            fg="#008fa6",
            bg="#f0f7ff",
        ).pack(side="left", pady=(6, 0))

        # Main Card
        card = tk.Frame(self, bg="#ffffff", bd=0, highlightbackground="#d8e6f8", highlightthickness=2)
        card.pack(fill="x", padx=20, pady=(0, 12))

        # Step 1: Pick File
        s1 = tk.Frame(card, bg="#ffffff")
        s1.pack(fill="x", padx=16, pady=(14, 8))
        tk.Label(
            s1, text="1. Pick your game file (main.nso)", font=("Segoe UI", 11, "bold"),
            fg="#182538", bg="#ffffff"
        ).pack(anchor="w")

        row1 = tk.Frame(s1, bg="#ffffff")
        row1.pack(fill="x", pady=(6, 0))
        tk.Entry(
            row1, textvariable=self.selected_file, font=("Segoe UI", 10),
            bg="#f5faff", relief="solid", bd=1
        ).pack(side="left", fill="x", expand=True, ipady=5, padx=(0, 8))
        tk.Button(
            row1, text="Browse...", command=self._browse_file,
            bg="#e2ecf8", fg="#182538", font=("Segoe UI", 10, "bold"),
            relief="flat", padx=14, pady=6, cursor="hand2"
        ).pack(side="right")

        # Step 2: Preset
        s2 = tk.Frame(card, bg="#ffffff")
        s2.pack(fill="x", padx=16, pady=8)
        tk.Label(
            s2, text="2. Choose your phone preset", font=("Segoe UI", 11, "bold"),
            fg="#182538", bg="#ffffff"
        ).pack(anchor="w")
        ttk.Combobox(
            s2, textvariable=self.preset_choice, values=list(PRESET_LABELS.keys()),
            state="readonly"
        ).pack(fill="x", pady=(6, 0))

        # Step 3: Buttons
        s3 = tk.Frame(card, bg="#ffffff")
        s3.pack(fill="x", padx=16, pady=(12, 14))
        self.btn_run = tk.Button(
            s3, text="Run on Game File", command=self._on_run_game,
            bg="#ff4554", fg="#ffffff", font=("Segoe UI", 11, "bold"),
            relief="flat", padx=18, pady=10, cursor="hand2"
        )
        self.btn_run.pack(side="left", fill="x", expand=True, padx=(0, 8))

        self.btn_test = tk.Button(
            s3, text="Run Self-Test (Demo)", command=self._on_run_selftest,
            bg="#16a34a", fg="#ffffff", font=("Segoe UI", 11, "bold"),
            relief="flat", padx=18, pady=10, cursor="hand2"
        )
        self.btn_test.pack(side="left", fill="x", expand=True)

        # Progress & Status
        prog_frame = tk.Frame(self, bg="#f0f7ff")
        prog_frame.pack(fill="x", padx=20)
        self.progress = ttk.Progressbar(prog_frame, mode="indeterminate")
        self.progress.pack(fill="x")
        tk.Label(
            prog_frame, textvariable=self.status_var, font=("Segoe UI", 9, "bold"),
            fg="#5a6c85", bg="#f0f7ff"
        ).pack(anchor="w", pady=(4, 6))

        # Output Log
        log_frame = tk.Frame(self, bg="#f0f7ff")
        log_frame.pack(fill="both", expand=True, padx=20, pady=(0, 10))
        self.log = scrolledtext.ScrolledText(
            log_frame, font=("Consolas", 9), bg="#0f172a", fg="#e2e8f0",
            insertbackground="#ffffff", relief="flat", wrap="word", height=10
        )
        self.log.pack(fill="both", expand=True)
        self._append_log("Welcome to Switch Buddy!\nPick a main.nso file or tap 'Run Self-Test (Demo)' to begin.\n")

        # Footer buttons
        foot = tk.Frame(self, bg="#f0f7ff")
        foot.pack(fill="x", padx=20, pady=(0, 14))
        tk.Button(
            foot, text="Check Installed Tools", command=self._on_check_tools,
            bg="#edf4fc", fg="#182538", font=("Segoe UI", 9, "bold"),
            relief="flat", padx=12, pady=6, cursor="hand2"
        ).pack(side="left", padx=(0, 8))
        tk.Button(
            foot, text="Save Log...", command=self._save_log,
            bg="#edf4fc", fg="#182538", font=("Segoe UI", 9, "bold"),
            relief="flat", padx=12, pady=6, cursor="hand2"
        ).pack(side="left", padx=(0, 8))
        tk.Button(
            foot, text="Clear Log", command=self._clear_log,
            bg="#edf4fc", fg="#182538", font=("Segoe UI", 9, "bold"),
            relief="flat", padx=12, pady=6, cursor="hand2"
        ).pack(side="right")

    def _browse_file(self) -> None:
        path = filedialog.askopenfilename(
            title="Pick an unencrypted Switch NSO file",
            filetypes=[("Switch NSO files", "*.nso"), ("All files", "*.*")],
        )
        if path:
            self.selected_file.set(path)
            self.status_var.set(f"Selected: {Path(path).name}")

    def _append_log(self, text: str) -> None:
        self.log.insert("end", text)
        self.log.see("end")

    def _clear_log(self) -> None:
        self.log.delete("1.0", "end")

    def _save_log(self) -> None:
        path = filedialog.asksaveasfilename(
            defaultextension=".txt",
            initialfile="switch_buddy_log.txt",
            filetypes=[("Text files", "*.txt")],
        )
        if path:
            Path(path).write_text(self.log.get("1.0", "end"), encoding="utf-8")
            self.status_var.set(f"Saved log to {Path(path).name}")

    def _set_busy(self, busy: bool, status: str) -> None:
        self._busy = busy
        state = "disabled" if busy else "normal"
        self.btn_run.configure(state=state)
        self.btn_test.configure(state=state)
        self.status_var.set(status)
        if busy:
            self.progress.start(12)
        else:
            self.progress.stop()

    def _on_check_tools(self) -> None:
        self._append_log("\n=== Tool Check ===\n")
        for tool in ("g++", "clang++", "cmake"):
            found = shutil.which(tool)
            self._append_log(f"  {tool:18s}: {'OK (' + found + ')' if found else 'MISSING'}\n")
        ndk = os.environ.get("ANDROID_NDK_HOME")
        self._append_log(f"  {'ANDROID_NDK_HOME':18s}: {'OK (' + ndk + ')' if ndk else 'MISSING'}\n")

    def _on_run_game(self) -> None:
        if self._busy:
            return
        game_path = self.selected_file.get().strip()
        if not game_path:
            messagebox.showinfo("Pick a File First", "Please pick an unencrypted main.nso file, or click 'Run Self-Test (Demo)'.")
            return
        if not Path(game_path).exists():
            messagebox.showerror("File Not Found", f"Could not find:\n{game_path}")
            return
        self._launch_worker(target_arg=game_path)

    def _on_run_selftest(self) -> None:
        if self._busy:
            return
        self._launch_worker(target_arg="--self-test")

    def _launch_worker(self, target_arg: str) -> None:
        preset_flag = PRESET_LABELS[self.preset_choice.get()]
        self._set_busy(True, "Running switch_loader...")
        threading.Thread(
            target=self._run_loader_bg, args=(preset_flag, target_arg), daemon=True
        ).start()

    def _run_loader_bg(self, preset_flag: str, target_arg: str) -> None:
        def emit(msg: str) -> None:
            self.after(0, self._append_log, msg)

        try:
            if not LOADER_BIN.exists():
                compiler = shutil.which("g++") or shutil.which("clang++")
                if not compiler:
                    emit("\n[ERROR] No C++ compiler (g++ or clang++) found on PATH.\n")
                    self.after(0, self._set_busy, False, "Missing C++ compiler.")
                    return

                emit(f"\n[Build] Compiling switch_loader with {Path(compiler).name}...\n")
                src_files = sorted(str(p) for p in (ROOT_DIR / "src").glob("*.cpp"))
                cmd_build = [
                    compiler, "-std=c++20", "-O2", "-pthread",
                    "-I" + str(ROOT_DIR / "src"), *src_files,
                    "-o", str(LOADER_BIN),
                ]
                res = subprocess.run(cmd_build, capture_output=True, text=True, cwd=str(ROOT_DIR))
                if res.returncode != 0:
                    emit(res.stderr + "\n[Build FAILED]\n")
                    self.after(0, self._set_busy, False, "Build failed. See log.")
                    return
                emit("[Build] Success!\n")

            cmd_run = [str(LOADER_BIN), f"--preset={preset_flag}", target_arg]
            emit(f"\n$ {' '.join(cmd_run)}\n")
            proc = subprocess.run(cmd_run, capture_output=True, text=True, cwd=str(ROOT_DIR))
            if proc.stdout:
                emit(proc.stdout)
            if proc.stderr:
                emit(proc.stderr)

            if proc.returncode == 0:
                self.after(0, self._set_busy, False, "Done! Everything ran cleanly.")
            else:
                self.after(0, self._set_busy, False, f"Exited with code {proc.returncode}.")
        except Exception as exc:
            emit(f"\n[ERROR] {exc}\n")
            self.after(0, self._set_busy, False, "Error occurred. See log.")


def main() -> None:
    app = SwitchBuddyApp()
    app.mainloop()


if __name__ == "__main__":
    main()

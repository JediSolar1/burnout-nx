#!/usr/bin/env python3
"""burnout-nx SD maker, the window (tools/burnout_sd_maker.bat starts it). The work is sd_maker.py's; this file only
asks for the disc image, the destination and where the NRO comes from, and shows the progress.

    python tools/sd_maker/sd_maker_gui.py
    python tools/sd_maker/sd_maker_gui.py --self-test   opens the window, checks its parts and closes (no input needed)
"""

import os
import queue
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sd_maker  # noqa: E402


class App:
    def __init__(self, root):
        self.root = root
        self.queue = queue.Queue()
        self.job = None
        self.worker = None
        root.title("Burnout Revenge: SD card maker (burnout-nx)")
        root.minsize(760, 620)
        pad = {"padx": 8, "pady": 4}

        self.image = tk.StringVar()
        self.dest = tk.StringVar()
        self.mode = tk.StringVar(value="reuse")
        self.nro_source = tk.StringVar()
        self.repo = tk.StringVar(value=sd_maker.REPO)
        self.settings = tk.StringVar(value="player")
        self.keep_settings = tk.BooleanVar(value=True)
        self.compress = tk.BooleanVar(value=False)
        self.disc_text = tk.StringVar(value="Choose your own Burnout Revenge (Xbox 360) disc image.")
        self.status = tk.StringVar(value="")

        frame = ttk.Frame(root)
        frame.pack(fill="both", expand=True, padx=6, pady=6)
        frame.columnconfigure(0, weight=1)

        box = ttk.LabelFrame(frame, text="1. Your disc image (.iso)")
        box.grid(row=0, column=0, sticky="ew", **pad)
        box.columnconfigure(0, weight=1)
        ttk.Entry(box, textvariable=self.image).grid(row=0, column=0, sticky="ew", **pad)
        ttk.Button(box, text="Browse...", command=self.pick_image).grid(row=0, column=1, **pad)
        self.check_button = ttk.Button(box, text="Check", command=self.check_image)
        self.check_button.grid(row=0, column=2, **pad)
        ttk.Label(box, textvariable=self.disc_text, wraplength=700, justify="left").grid(
            row=1, column=0, columnspan=3, sticky="w", **pad)

        box = ttk.LabelFrame(frame, text="2. Where to make the folder (the SD card's root, or any folder)")
        box.grid(row=1, column=0, sticky="ew", **pad)
        box.columnconfigure(0, weight=1)
        ttk.Entry(box, textvariable=self.dest).grid(row=0, column=0, sticky="ew", **pad)
        ttk.Button(box, text="Browse...", command=self.pick_dest).grid(row=0, column=1, **pad)
        ttk.Label(box, text="switch\\burnout-nx is made inside it: burnout-nx.nro, renut.toml and game_root "
                            "(about 3.9 GB).").grid(row=1, column=0, columnspan=2, sticky="w", **pad)

        box = ttk.LabelFrame(frame, text="3. The NRO")
        box.grid(row=2, column=0, sticky="ew", **pad)
        box.columnconfigure(1, weight=1)
        ttk.Radiobutton(box, text="Use a finished build", variable=self.mode, value="reuse",
                        command=self.mode_changed).grid(row=0, column=0, sticky="w", **pad)
        self.nro_entry = ttk.Entry(box, textvariable=self.nro_source)
        self.nro_entry.grid(row=0, column=1, sticky="ew", **pad)
        self.nro_folder = ttk.Button(box, text="Folder...", command=self.pick_nro_folder)
        self.nro_folder.grid(row=0, column=2, **pad)
        self.nro_file = ttk.Button(box, text="File...", command=self.pick_nro_file)
        self.nro_file.grid(row=0, column=3, **pad)
        ttk.Radiobutton(box, text="Build it on this PC from the disc", variable=self.mode, value="build",
                        command=self.mode_changed).grid(row=1, column=0, sticky="w", **pad)
        self.repo_entry = ttk.Entry(box, textvariable=self.repo)
        self.repo_entry.grid(row=1, column=1, sticky="ew", **pad)
        self.repo_button = ttk.Button(box, text="Repository...", command=self.pick_repo)
        self.repo_button.grid(row=1, column=2, **pad)
        self.prereq_button = ttk.Button(box, text="Check tools", command=self.show_prereqs)
        self.prereq_button.grid(row=1, column=3, **pad)
        ttk.Label(box, wraplength=700, justify="left",
                  text="A finished build is a build folder (renut.nro), a release folder or an .nro made from this "
                       "repository. Building here runs the whole pipeline of BUILDING.md: it needs the development "
                       "tools and takes a few hours the first time.").grid(
            row=2, column=0, columnspan=4, sticky="w", **pad)

        box = ttk.LabelFrame(frame, text="4. Settings (renut.toml)")
        box.grid(row=3, column=0, sticky="ew", **pad)
        ttk.Radiobutton(box, text="Player (no logs, no counter)", variable=self.settings, value="player").grid(
            row=0, column=0, sticky="w", **pad)
        ttk.Radiobutton(box, text="Tester (frame-rate counter, logs and profile files)", variable=self.settings,
                        value="tester").grid(row=0, column=1, sticky="w", **pad)
        ttk.Checkbutton(box, text="Keep a renut.toml that is already there", variable=self.keep_settings).grid(
            row=0, column=2, sticky="w", **pad)
        lz4_ok, ffmpeg_ok = sd_maker.compress_available()
        ttk.Checkbutton(box, text="Compress the game (about 1.1 GB smaller; %s)" % (
            "H.265 movies and LZ4 blocks" if lz4_ok and ffmpeg_ok else
            "LZ4 blocks, movies kept: no ffmpeg on PATH" if lz4_ok else "unavailable: pip install lz4"),
            variable=self.compress, state="normal" if lz4_ok else "disabled").grid(
            row=1, column=0, columnspan=3, sticky="w", **pad)

        row = ttk.Frame(frame)
        row.grid(row=4, column=0, sticky="ew", **pad)
        row.columnconfigure(2, weight=1)
        self.go = ttk.Button(row, text="Make the SD folder", command=self.start)
        self.go.grid(row=0, column=0, **pad)
        self.cancel = ttk.Button(row, text="Cancel", command=self.cancel_job, state="disabled")
        self.cancel.grid(row=0, column=1, **pad)
        self.bar = ttk.Progressbar(row, maximum=1000)
        self.bar.grid(row=0, column=2, sticky="ew", **pad)
        ttk.Label(frame, textvariable=self.status).grid(row=5, column=0, sticky="w", **pad)

        logbox = ttk.Frame(frame)
        logbox.grid(row=6, column=0, sticky="nsew", **pad)
        frame.rowconfigure(6, weight=1)
        logbox.columnconfigure(0, weight=1)
        logbox.rowconfigure(0, weight=1)
        self.log = tk.Text(logbox, height=12, wrap="none", state="disabled")
        self.log.grid(row=0, column=0, sticky="nsew")
        scroll = ttk.Scrollbar(logbox, command=self.log.yview)
        scroll.grid(row=0, column=1, sticky="ns")
        self.log.configure(yscrollcommand=scroll.set)

        self.mode_changed()
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.after(100, self.pump)

    # ----- choices -----
    def pick_image(self):
        path = filedialog.askopenfilename(title="Your Burnout Revenge disc image",
                                          filetypes=[("Disc images", "*.iso"), ("All files", "*.*")])
        if path:
            self.image.set(os.path.normpath(path))
            self.check_image()

    def pick_dest(self):
        path = filedialog.askdirectory(title="The SD card's root, or a folder")
        if path:
            self.dest.set(os.path.normpath(path))

    def pick_nro_folder(self):
        path = filedialog.askdirectory(title="A finished build: build folder or release folder")
        if path:
            self.nro_source.set(os.path.normpath(path))

    def pick_nro_file(self):
        path = filedialog.askopenfilename(title="A finished build's NRO",
                                          filetypes=[("Switch NRO", "*.nro"), ("All files", "*.*")])
        if path:
            self.nro_source.set(os.path.normpath(path))

    def pick_repo(self):
        path = filedialog.askdirectory(title="The burnout-nx checkout to build in")
        if path:
            self.repo.set(os.path.normpath(path))

    def mode_changed(self):
        reuse = self.mode.get() == "reuse"
        for widget in (self.nro_entry, self.nro_folder, self.nro_file):
            widget.configure(state="normal" if reuse else "disabled")
        for widget in (self.repo_entry, self.repo_button, self.prereq_button):
            widget.configure(state="disabled" if reuse else "normal")

    def show_prereqs(self):
        rows = sd_maker.prerequisites(os.path.abspath(self.repo.get()))
        for name, ok, detail in rows:
            self.write("%s  %s: %s" % ("ok     " if ok else "MISSING", name, detail))
        missing = [name for name, ok, _ in rows if not ok]
        self.status.set("The build needs: " + ", ".join(missing) if missing else "Every tool the build needs was found.")

    # ----- work -----
    def busy(self, on):
        self.go.configure(state="disabled" if on else "normal")
        self.check_button.configure(state="disabled" if on else "normal")
        self.cancel.configure(state="normal" if on else "disabled")

    def run(self, work):
        if self.worker and self.worker.is_alive():
            return
        self.job = sd_maker.Job(log=lambda text: self.queue.put(("log", text)),
                                progress=lambda done, total, text: self.queue.put(("progress", done, total, text)))
        job = self.job

        def target():
            try:
                self.queue.put(("done", work(job)))
            except sd_maker.MakerError as error:
                self.queue.put(("error", str(error)))
            except Exception as error:  # a fault of the tool: show it instead of a silent dead thread
                self.queue.put(("error", "%s: %s" % (type(error).__name__, error)))

        self.busy(True)
        self.worker = threading.Thread(target=target, daemon=True)
        self.worker.start()

    def check_image(self):
        image = self.image.get().strip()
        if not image:
            return
        self.disc_text.set("Reading the disc image...")

        def work(job):
            try:
                disc = sd_maker.DiscImage(image)
                disc.check_xex(job)
            except sd_maker.MakerError as error:
                self.queue.put(("disc", str(error)))
                raise
            self.queue.put(("disc", "This is the right disc. " + disc.summary()))
            return None

        self.run(work)

    def start(self):
        image, dest = self.image.get().strip(), self.dest.get().strip()
        build = self.mode.get() == "build"
        if not image or not dest:
            messagebox.showinfo("SD card maker", "Choose the disc image and where to make the folder.")
            return
        if not build and not self.nro_source.get().strip():
            messagebox.showinfo("SD card maker", "Choose the finished build, or pick 'Build it on this PC'.")
            return
        if build and not messagebox.askokcancel(
                "SD card maker", "Building the NRO runs the whole build of BUILDING.md in\n%s\nIt can take a few "
                                 "hours the first time and uses the whole PC. Start it?" % self.repo.get()):
            return
        nro_source, repo = self.nro_source.get().strip(), os.path.abspath(self.repo.get().strip())
        settings, keep, compress = self.settings.get(), self.keep_settings.get(), self.compress.get()

        def work(job):
            return sd_maker.make_sd(image, dest, job, nro_source=nro_source or None, build=build, repo=repo,
                                    settings=settings, keep_settings=keep, compress=compress)

        self.run(work)

    def cancel_job(self):
        if self.job:
            self.job.cancel_event.set()
            self.status.set("Cancelling...")

    def write(self, text):
        self.log.configure(state="normal")
        self.log.insert("end", text + "\n")
        if int(self.log.index("end-1c").split(".")[0]) > 4000:
            self.log.delete("1.0", "1000.0")
        self.log.see("end")
        self.log.configure(state="disabled")

    def pump(self):
        try:
            for _ in range(400):
                item = self.queue.get_nowait()
                kind = item[0]
                if kind == "log":
                    self.write(item[1])
                elif kind == "progress":
                    _, done, total, text = item
                    self.bar.configure(value=1000 * done / total if total else 0)
                    self.status.set(text)
                elif kind == "disc":
                    self.disc_text.set(item[1])
                elif kind == "done":
                    self.busy(False)
                    if item[1]:
                        self.bar.configure(value=1000)
                        self.status.set("Done: " + item[1])
                        messagebox.showinfo("SD card maker", "Done.\n\n%s\n\nCopy the 'switch' folder to the root of "
                                            "the SD card if it is not there already." % item[1])
                elif kind == "error":
                    self.busy(False)
                    self.write("error: " + item[1])
                    self.status.set("Stopped.")
                    if item[1] != "Cancelled.":
                        messagebox.showerror("SD card maker", item[1])
        except queue.Empty:
            pass
        self.root.after(100, self.pump)

    def close(self):
        if self.worker and self.worker.is_alive():
            if not messagebox.askokcancel("SD card maker", "Work is running. Cancel it and close?"):
                return
            self.job.cancel_event.set()
            self.worker.join(timeout=20)
        self.root.destroy()


def main():
    root = tk.Tk()
    app = App(root)
    if "--self-test" in sys.argv:
        app.mode.set("build")
        app.mode_changed()
        app.show_prereqs()
        root.update()
        assert str(app.nro_entry.cget("state")) == "disabled" and str(app.repo_entry.cget("state")) == "normal"
        print("self-test: window built, %d log lines" % (int(app.log.index("end-1c").split(".")[0]) - 1))
        root.destroy()
        return 0
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())

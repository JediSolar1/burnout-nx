#!/usr/bin/env python3
"""burnout-nx SD maker, the window (tools/burnout_sd_maker.bat starts it). The work is sd_maker.py's; this file asks
for the choices in five steps and shows the run:

    1. the disc image          checked as soon as it is chosen
    2. the output location     an SD card in a reader, or a folder; the files that will be made are listed
    3. the build mode          General Release or Tester: the same game program, another renut.toml
    4. compression             off, packed, or packed with H.265 movies (tools/burnout_media)
    5. Build                   every check first, then the run, then a check of what was written
    Advanced                   where the NRO comes from, the movie encoder, the work folder, the settings file

    python tools/sd_maker/sd_maker_gui.py
    python tools/sd_maker/sd_maker_gui.py --self-test   opens the window, checks its parts and closes (no input needed)

Nothing here depends on the folder the tool is started from: every path comes from this file's own location.
"""

import datetime
import os
import queue
import sys
import threading
import time
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sd_maker  # noqa: E402

TITLE = "Burnout Revenge: SD card maker (burnout-nx)"
WRAP = 820


def clock(seconds):
    seconds = int(seconds)
    return "%02d:%02d:%02d" % (seconds // 3600, seconds // 60 % 60, seconds % 60)


class App:
    def __init__(self, root):
        self.root = root
        self.queue = queue.Queue()
        self.job = None
        self.worker = None
        self.checker = None
        self.disc = None            # the checked DiscImage of the path in disc_path
        self.disc_path = None
        self.started = None         # time.time() of the running job
        self.package = None         # the folder of the last finished run
        self.log_lines = []
        self.inputs = []            # widgets locked while a run works
        root.title(TITLE)
        root.minsize(860, 640)
        pad = {"padx": 8, "pady": 3}

        style = ttk.Style(root)
        style.configure("Build.TButton", font=("Segoe UI", 12, "bold"), padding=(18, 8))
        style.configure("Hint.TLabel", foreground="#555555")
        style.configure("Good.TLabel", foreground="#1a7f37")
        style.configure("Bad.TLabel", foreground="#b42318")
        style.configure("Stage.TLabel", font=("Segoe UI", 10, "bold"))

        self.image = tk.StringVar()
        self.dest = tk.StringVar()
        self.mode = tk.StringVar(value="release")
        self.compression = tk.StringVar(value="off")
        self.nro_mode = tk.StringVar(value="reuse")
        self.nro_source = tk.StringVar()
        self.repo = tk.StringVar(value=sd_maker.REPO)
        self.encoder = tk.StringVar(value="nvenc")
        self.work = tk.StringVar(value=sd_maker.default_work_folder())
        self.clean_work = tk.BooleanVar(value=False)
        self.keep_settings = tk.BooleanVar(value=True)
        self.disc_text = tk.StringVar(value="Choose your own Burnout Revenge (Xbox 360) disc image. Supported: a "
                                            "plain .iso (XGD2, XGD3 or a game partition image).")
        self.layout_text = tk.StringVar()
        self.nro_text = tk.StringVar()
        self.stage_text = tk.StringVar(value="Not started")
        self.time_text = tk.StringVar(value="Elapsed 00:00:00")
        self.status = tk.StringVar(value="")
        self.percent = tk.StringVar(value="")

        outer = ttk.Frame(root)
        outer.pack(fill="both", expand=True, padx=6, pady=4)
        outer.columnconfigure(0, weight=1)
        outer.rowconfigure(0, weight=3)
        outer.rowconfigure(1, weight=2, minsize=230)
        self.canvas = tk.Canvas(outer, highlightthickness=0, borderwidth=0)
        self.canvas.grid(row=0, column=0, sticky="nsew")
        steps_scroll = ttk.Scrollbar(outer, command=self.canvas.yview)
        steps_scroll.grid(row=0, column=1, sticky="ns")
        self.canvas.configure(yscrollcommand=steps_scroll.set)
        frame = ttk.Frame(self.canvas)
        frame.columnconfigure(0, weight=1)
        inner = self.canvas.create_window((0, 0), window=frame, anchor="nw")
        frame.bind("<Configure>", lambda _e: self.canvas.configure(scrollregion=self.canvas.bbox("all")))
        self.canvas.bind("<Configure>", lambda e: self.canvas.itemconfigure(inner, width=e.width))
        self.canvas.bind_all("<MouseWheel>", self.wheel)
        self.steps = frame

        # ----- 1. the disc image -----
        box = ttk.LabelFrame(frame, text="1. Select your disc image")
        box.grid(row=0, column=0, sticky="ew", **pad)
        box.columnconfigure(0, weight=1)
        entry = ttk.Entry(box, textvariable=self.image)
        entry.grid(row=0, column=0, sticky="ew", **pad)
        entry.bind("<Return>", lambda _e: self.check_image())
        entry.bind("<FocusOut>", lambda _e: self.check_image())
        browse = ttk.Button(box, text="Browse...", command=self.pick_image)
        browse.grid(row=0, column=1, **pad)
        self.disc_label = ttk.Label(box, textvariable=self.disc_text, wraplength=WRAP, justify="left",
                                    style="Hint.TLabel")
        self.disc_label.grid(row=1, column=0, columnspan=2, sticky="w", **pad)
        self.inputs += [entry, browse]

        # ----- 2. the output location -----
        box = ttk.LabelFrame(frame, text="2. Choose the output location")
        box.grid(row=1, column=0, sticky="ew", **pad)
        box.columnconfigure(0, weight=1)
        self.dest_box = ttk.Combobox(box, textvariable=self.dest)
        self.dest_box.grid(row=0, column=0, sticky="ew", **pad)
        self.dest_box.bind("<<ComboboxSelected>>", self.drive_chosen)
        folder = ttk.Button(box, text="Folder...", command=self.pick_dest)
        folder.grid(row=0, column=1, **pad)
        refresh = ttk.Button(box, text="Find SD cards", command=self.find_drives)
        refresh.grid(row=0, column=2, **pad)
        ttk.Label(box, textvariable=self.layout_text, justify="left", font=("Consolas", 9)).grid(
            row=1, column=0, columnspan=3, sticky="w", **pad)
        ttk.Label(box, wraplength=WRAP, justify="left", style="Hint.TLabel",
                  text="Pick the SD card itself and the files land where the console looks for them: "
                       "sdmc:/switch/burnout-nx/burnout-nx.nro, with renut.toml and game_root beside it. If you pick "
                       "a folder instead, copy its 'switch' folder to the root of the card afterwards. Start the "
                       "game from the homebrew menu opened in application mode (hold R while starting any game); "
                       "the console needs custom firmware (Atmosphere).").grid(
            row=2, column=0, columnspan=3, sticky="w", **pad)
        self.dest.trace_add("write", lambda *_a: self.show_layout())
        self.inputs += [self.dest_box, folder, refresh]

        # ----- 3. the build mode -----
        box = ttk.LabelFrame(frame, text="3. Choose a build mode")
        box.grid(row=2, column=0, sticky="ew", **pad)
        r = ttk.Radiobutton(box, text="General Release (recommended)", variable=self.mode, value="release")
        r.grid(row=0, column=0, sticky="w", **pad)
        ttk.Label(box, style="Hint.TLabel", text="For playing. No counters on screen and no log files.").grid(
            row=0, column=1, sticky="w", **pad)
        t = ttk.Radiobutton(box, text="Tester", variable=self.mode, value="tester")
        t.grid(row=1, column=0, sticky="w", **pad)
        ttk.Label(box, style="Hint.TLabel", wraplength=640, justify="left",
                  text="For helping improve the port. Shows the frame rate and writes log and profile files to the "
                       "card's logs folder, to send to a developer or an AI coding agent. Costs a little speed.").grid(
            row=1, column=1, sticky="w", **pad)
        ttk.Label(box, style="Hint.TLabel", wraplength=WRAP, justify="left",
                  text="Both modes use the same game program. The mode sets renut.toml (and, for Tester, the "
                       "profile flag file), so you can switch later by running this tool again.").grid(
            row=2, column=0, columnspan=2, sticky="w", **pad)
        self.inputs += [r, t]

        # ----- 4. settings -----
        box = ttk.LabelFrame(frame, text="4. Compression")
        box.grid(row=3, column=0, sticky="ew", **pad)
        tools = sd_maker.compression_tools()
        self.tools = tools
        rows = (
            ("off", "Off (default)",
             "Fastest to make, about 3.9 GB on the card. Works with every build of the port."),
            ("pack", "Smaller",
             "Packs the track and menu data (LZ4). Takes longer to make, is somewhat smaller, and nothing changes in "
             "the game." + ("" if tools["lz4"] else "  Unavailable: Python's lz4 module is not installed.")),
            ("full", "Smallest",
             "Also re-encodes the movies as H.265: about 1.1 GB smaller in all. Much the longest to make (every "
             "movie is encoded and checked). Needs ffmpeg, and an NRO built with the movie decoder."
             + ("" if tools["lz4"] and (tools["nvenc"] or tools["x265"]) else
                "  Unavailable: " + ("no ffmpeg with an H.265 encoder was found on PATH." if tools["lz4"] else
                                     "Python's lz4 module is not installed."))),
        )
        for index, (value, text, hint) in enumerate(rows):
            usable = value == "off" or (tools["lz4"] and (value == "pack" or tools["nvenc"] or tools["x265"]))
            radio = ttk.Radiobutton(box, text=text, variable=self.compression, value=value,
                                    state="normal" if usable else "disabled", command=self.show_nro)
            radio.grid(row=index, column=0, sticky="nw", **pad)
            ttk.Label(box, text=hint, style="Hint.TLabel", wraplength=690, justify="left").grid(
                row=index, column=1, sticky="w", **pad)
            if usable:
                self.inputs.append(radio)
        if not tools["nvenc"] and tools["x265"]:
            self.encoder.set("x265")

        # ----- Advanced -----
        self.advanced_open = False
        self.advanced_button = ttk.Button(frame, text="Advanced options...", command=self.toggle_advanced)
        self.advanced_button.grid(row=4, column=0, sticky="w", **pad)
        self.advanced = tk.Toplevel(root)
        self.advanced.withdraw()
        self.advanced.title("Advanced options")
        self.advanced.transient(root)
        self.advanced.protocol("WM_DELETE_WINDOW", self.toggle_advanced)
        adv = ttk.Frame(self.advanced)
        adv.pack(fill="both", expand=True, padx=6, pady=6)
        adv.columnconfigure(1, weight=1)
        a = ttk.Radiobutton(adv, text="Use a finished NRO", variable=self.nro_mode, value="reuse",
                            command=self.nro_mode_changed)
        a.grid(row=0, column=0, sticky="w", **pad)
        self.nro_box = ttk.Combobox(adv, textvariable=self.nro_source)
        self.nro_box.grid(row=0, column=1, sticky="ew", **pad)
        self.nro_folder = ttk.Button(adv, text="Folder...", command=self.pick_nro_folder)
        self.nro_folder.grid(row=0, column=2, **pad)
        self.nro_file = ttk.Button(adv, text="File...", command=self.pick_nro_file)
        self.nro_file.grid(row=0, column=3, **pad)
        b = ttk.Radiobutton(adv, text="Build it on this PC from the disc", variable=self.nro_mode, value="build",
                            command=self.nro_mode_changed)
        b.grid(row=1, column=0, sticky="w", **pad)
        self.repo_entry = ttk.Entry(adv, textvariable=self.repo)
        self.repo_entry.grid(row=1, column=1, sticky="ew", **pad)
        self.repo_button = ttk.Button(adv, text="Source...", command=self.pick_repo)
        self.repo_button.grid(row=1, column=2, **pad)
        self.prereq_button = ttk.Button(adv, text="Check tools", command=self.show_prereqs)
        self.prereq_button.grid(row=1, column=3, **pad)
        ttk.Label(adv, style="Hint.TLabel", wraplength=WRAP, justify="left",
                  text="The NRO is the game's own code, recompiled, so it is made from your disc and never shipped "
                       "with this tool. Building runs the whole pipeline of BUILDING.md in the burnout-nx source "
                       "folder: it needs the development tools and takes a few hours the first time. A finished NRO "
                       "is a build folder, a release folder or an .nro made from that source.").grid(
            row=2, column=0, columnspan=4, sticky="w", **pad)
        ttk.Label(adv, text="Movie encoder (Smallest)").grid(row=3, column=0, sticky="w", **pad)
        enc = ttk.Frame(adv)
        enc.grid(row=3, column=1, columnspan=3, sticky="w")
        e1 = ttk.Radiobutton(enc, text="NVIDIA graphics card (fast)", variable=self.encoder, value="nvenc",
                             state="normal" if tools["nvenc"] else "disabled")
        e1.pack(side="left", padx=8)
        e2 = ttk.Radiobutton(enc, text="x265 on the processor (slow, any PC)", variable=self.encoder, value="x265",
                             state="normal" if tools["x265"] else "disabled")
        e2.pack(side="left", padx=8)
        ttk.Label(adv, text="Work folder (compression)").grid(row=4, column=0, sticky="w", **pad)
        work_entry = ttk.Entry(adv, textvariable=self.work)
        work_entry.grid(row=4, column=1, sticky="ew", **pad)
        work_button = ttk.Button(adv, text="Folder...", command=self.pick_work)
        work_button.grid(row=4, column=2, **pad)
        clean = ttk.Checkbutton(adv, text="Delete it when done", variable=self.clean_work)
        clean.grid(row=4, column=3, sticky="w", **pad)
        ttk.Label(adv, style="Hint.TLabel", wraplength=WRAP, justify="left",
                  text="With compression the disc is first extracted here (about 3.9 GB), then compressed onto the "
                       "card. Keeping it makes the next run quick; deleting it frees the space. Only a folder this "
                       "tool made is ever deleted.").grid(row=5, column=0, columnspan=4, sticky="w", **pad)
        keep = ttk.Checkbutton(adv, text="Keep a renut.toml that is already at the output location (your own "
                                         "settings win over the build mode)", variable=self.keep_settings)
        keep.grid(row=6, column=0, columnspan=4, sticky="w", **pad)
        self.inputs += [a, b, self.nro_box, self.nro_folder, self.nro_file, self.repo_entry, self.repo_button,
                        self.prereq_button, work_entry, work_button, clean, keep]
        self.inputs += [w for w, ok in ((e1, tools["nvenc"]), (e2, tools["x265"])) if ok]
        ttk.Button(adv, text="Close", command=self.toggle_advanced).grid(row=7, column=3, sticky="e", **pad)

        # ----- 5. Build -----
        box = ttk.LabelFrame(frame, text="5. Build")
        box.grid(row=6, column=0, sticky="ew", **pad)
        box.columnconfigure(2, weight=1)
        self.go = ttk.Button(box, text="Build", style="Build.TButton", command=self.start)
        self.go.grid(row=0, column=0, rowspan=2, **pad)
        self.cancel = ttk.Button(box, text="Cancel", command=self.cancel_job, state="disabled")
        self.cancel.grid(row=0, column=1, rowspan=2, **pad)
        ttk.Label(box, textvariable=self.nro_text, wraplength=600, justify="left", style="Hint.TLabel").grid(
            row=0, column=2, sticky="w", **pad)
        ttk.Label(box, style="Hint.TLabel", wraplength=600, justify="left",
                  text="Build checks everything first (disc, space, write access, tools) and changes nothing until "
                       "those checks pass.").grid(row=1, column=2, sticky="w", **pad)

        # ----- Logs and progress -----
        box = ttk.LabelFrame(outer, text="Logs and progress")
        box.grid(row=1, column=0, columnspan=2, sticky="nsew", **pad)
        box.columnconfigure(0, weight=1)
        box.rowconfigure(3, weight=1)
        top = ttk.Frame(box)
        top.grid(row=0, column=0, sticky="ew", **pad)
        top.columnconfigure(0, weight=1)
        ttk.Label(top, textvariable=self.stage_text, style="Stage.TLabel").grid(row=0, column=0, sticky="w")
        ttk.Label(top, textvariable=self.time_text).grid(row=0, column=1, sticky="e")
        bar = ttk.Frame(box)
        bar.grid(row=1, column=0, sticky="ew", **pad)
        bar.columnconfigure(0, weight=1)
        self.bar = ttk.Progressbar(bar, maximum=1000)
        self.bar.grid(row=0, column=0, sticky="ew")
        ttk.Label(bar, textvariable=self.percent, width=6, anchor="e").grid(row=0, column=1)
        self.status_label = ttk.Label(box, textvariable=self.status, wraplength=WRAP, justify="left")
        self.status_label.grid(row=2, column=0, sticky="w", **pad)
        logbox = ttk.Frame(box)
        logbox.grid(row=3, column=0, sticky="nsew", **pad)
        logbox.columnconfigure(0, weight=1)
        logbox.rowconfigure(0, weight=1)
        self.log = tk.Text(logbox, height=8, wrap="none", state="disabled", font=("Consolas", 9))
        self.log.grid(row=0, column=0, sticky="nsew")
        scroll = ttk.Scrollbar(logbox, command=self.log.yview)
        scroll.grid(row=0, column=1, sticky="ns")
        self.log.configure(yscrollcommand=scroll.set)
        self.log.tag_configure("error", foreground="#b42318")
        self.log.tag_configure("warning", foreground="#9a6700")
        self.log.tag_configure("good", foreground="#1a7f37")
        self.log.tag_configure("stage", font=("Consolas", 9, "bold"))
        buttons = ttk.Frame(box)
        buttons.grid(row=4, column=0, sticky="ew", **pad)
        ttk.Button(buttons, text="Copy log", command=self.copy_log).pack(side="left", padx=4)
        ttk.Button(buttons, text="Save log...", command=self.save_log).pack(side="left", padx=4)
        self.open_button = ttk.Button(buttons, text="Open Output Folder", command=self.open_output, state="disabled")
        self.open_button.pack(side="right", padx=4)

        self.find_drives(quiet=True)
        self.find_builds()
        self.nro_mode_changed()
        self.show_layout()
        # As tall as the steps need, when the screen has the room; otherwise the steps scroll.
        root.update_idletasks()
        want = frame.winfo_reqheight()
        self.canvas.configure(height=min(want, max(260, root.winfo_screenheight() - 420)))
        self.steps_height = want
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.after(100, self.pump)
        root.after(500, self.tick)

    # ----- choices -----
    def pick_image(self):
        path = filedialog.askopenfilename(title="Your Burnout Revenge disc image",
                                          filetypes=[("Xbox 360 disc images", "*.iso"), ("All files", "*.*")])
        if path:
            self.image.set(os.path.normpath(path))
            self.check_image()

    def pick_dest(self):
        path = filedialog.askdirectory(title="The SD card's root, or a folder")
        if path:
            self.dest.set(os.path.normpath(path))

    def find_drives(self, quiet=False):
        drives = sd_maker.removable_drives()
        self.drives = {"%s  (%s, removable)" % (root, label): root for root, label in drives}
        self.dest_box.configure(values=list(self.drives))
        if not quiet:
            self.write("SD cards found: %s" % (", ".join(self.drives) if drives else
                                               "none. Put the card in a reader, or choose a folder."))
            if len(drives) == 1 and not self.dest.get().strip():
                self.dest.set(drives[0][0])

    def drive_chosen(self, _event=None):
        root = self.drives.get(self.dest.get())
        if root:
            self.dest.set(root)

    def show_layout(self):
        dest = self.dest.get().strip()
        if dest:
            self.layout_text.set("\n".join(sd_maker.output_layout(dest)))
        else:
            self.layout_text.set("<location>\\switch\\burnout-nx\\burnout-nx.nro, renut.toml, game_root\\")

    def find_builds(self):
        self.builds = {"%s  (%s)" % (path, text): path for path, text in sd_maker.finished_builds(sd_maker.REPO)}
        self.nro_box.configure(values=list(self.builds))
        self.nro_box.bind("<<ComboboxSelected>>", lambda _e: self.nro_source.set(
            self.builds.get(self.nro_source.get(), self.nro_source.get())))
        if self.builds:
            self.nro_source.set(next(iter(self.builds.values())))
        elif sd_maker.is_checkout(sd_maker.REPO):
            self.nro_mode.set("build")
        self.nro_source.trace_add("write", lambda *_a: self.show_nro())
        self.repo.trace_add("write", lambda *_a: self.show_nro())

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
        path = filedialog.askdirectory(title="The burnout-nx source folder to build in")
        if path:
            self.repo.set(os.path.normpath(path))

    def pick_work(self):
        path = filedialog.askdirectory(title="Work folder for the extracted disc")
        if path:
            self.work.set(os.path.normpath(path))

    def toggle_advanced(self):
        self.advanced_open = not self.advanced_open
        if self.advanced_open:
            self.advanced.deiconify()
            self.advanced.lift()
        else:
            self.advanced.withdraw()

    def wheel(self, event):
        # The steps scroll with the wheel when they do not fit; the log keeps its own scrolling.
        if event.widget is self.log or self.canvas.winfo_height() >= self.steps_height:
            return
        self.canvas.yview_scroll(-1 if event.delta > 0 else 1, "units")

    def nro_mode_changed(self):
        if self.worker and self.worker.is_alive():
            return
        reuse = self.nro_mode.get() == "reuse"
        for widget in (self.nro_box, self.nro_folder, self.nro_file):
            widget.configure(state="normal" if reuse else "disabled")
        for widget in (self.repo_entry, self.repo_button, self.prereq_button):
            widget.configure(state="disabled" if reuse else "normal")
        self.show_nro()

    def show_nro(self):
        if self.nro_mode.get() == "build":
            text = "Game program: will be built on this PC in %s (a few hours the first time)." % self.repo.get()
        elif self.nro_source.get().strip():
            text = "Game program: the finished NRO at %s." % self.nro_source.get().strip()
        else:
            text = ("Game program: none found on this PC yet. Open Advanced options to choose a finished NRO or to "
                    "build it here.")
        self.nro_text.set(text + " Change it under Advanced options.")

    def show_prereqs(self):
        rows = sd_maker.prerequisites(os.path.abspath(self.repo.get()))
        for name, ok, detail in rows:
            self.write("%s  %s: %s" % ("ok     " if ok else "MISSING", name, detail), None if ok else "error")
        missing = [name for name, ok, _ in rows if not ok]
        self.set_status("The build needs: " + ", ".join(missing) + ". See BUILDING.md section 1." if missing else
                        "Every tool the build needs was found.", "Bad.TLabel" if missing else "Good.TLabel")

    def options(self):
        build = self.nro_mode.get() == "build"
        return sd_maker.Options(
            self.image.get().strip(), self.dest.get().strip(), mode=self.mode.get(),
            nro_source=None if build else (self.nro_source.get().strip() or None), build=build,
            repo=self.repo.get().strip() or sd_maker.REPO, compression=self.compression.get(),
            encoder=self.encoder.get(), keep_settings=self.keep_settings.get(),
            work=self.work.get().strip() or None, clean_work=self.clean_work.get())

    # ----- the disc check (its own short thread, so the window stays live) -----
    def check_image(self):
        image = self.image.get().strip()
        if not image or image == self.disc_path or (self.checker and self.checker.is_alive()) or \
                (self.worker and self.worker.is_alive()):
            return
        self.disc, self.disc_path = None, image
        self.disc_text.set("Reading the disc image...")
        self.disc_label.configure(style="Hint.TLabel")

        def target():
            try:
                disc = sd_maker.DiscImage(image)
                disc.check_xex()
                self.queue.put(("disc", image, disc, "This is the right disc. " + disc.summary(), ""))
            except sd_maker.MakerError as error:
                self.queue.put(("disc", image, None, str(error), error.hint))
            except OSError as error:
                self.queue.put(("disc", image, None, "The file cannot be read: %s" % (error.strerror or error),
                                "Check that it is not open in another program."))

        self.checker = threading.Thread(target=target, daemon=True)
        self.checker.start()

    # ----- the run -----
    def lock(self, on):
        for widget in self.inputs:
            try:
                widget.configure(state="disabled" if on else "normal")
            except tk.TclError:
                pass
        self.go.configure(state="disabled" if on else "normal")
        self.cancel.configure(state="normal" if on else "disabled")
        if not on:
            self.nro_mode_changed()

    def start(self):
        if self.worker and self.worker.is_alive():
            return                      # one run at a time
        try:
            options = self.options()
        except sd_maker.MakerError as error:
            self.fail(str(error), error.hint)
            return
        if options.build and not messagebox.askokcancel(
                TITLE, "Building the game program runs the whole build of BUILDING.md in\n%s\n\nIt can take a few "
                       "hours the first time and uses the whole PC. Start it?" % options.repo):
            return
        self.package = None
        self.open_button.configure(state="disabled")
        self.set_status("")
        self.write("----- %s -----" % datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), "stage")
        self.job = sd_maker.Job(
            log=lambda text: self.queue.put(("log", text)),
            progress=lambda done, total, text: self.queue.put(("progress", done, total, text)),
            stage=lambda index, count, name: self.queue.put(("stage", index, count, name)))
        job, disc = self.job, self.disc if self.disc_path == options.image else None

        def target():
            try:
                self.queue.put(("done", sd_maker.run(options, job, disc)))
            except sd_maker.MakerError as error:
                self.queue.put(("error", str(error), error.hint))
            except Exception as error:  # a fault of the tool: show it instead of a silent dead thread
                self.queue.put(("error", "%s: %s" % (type(error).__name__, error),
                                "This is a fault in the tool. Save the log and send it to the developer."))

        self.lock(True)
        self.started = time.time()
        self.stage_text.set("Starting")
        self.worker = threading.Thread(target=target, daemon=True)
        self.worker.start()

    def cancel_job(self):
        if self.job and self.worker and self.worker.is_alive():
            self.job.cancel_event.set()
            self.set_status("Cancelling: waiting for the current step to stop...")

    def finish(self):
        self.lock(False)
        self.bar.stop()
        self.bar.configure(mode="determinate")
        if self.started:
            self.time_text.set("Elapsed " + clock(time.time() - self.started))
        self.started = None

    def fail(self, text, hint):
        cancelled = text == "Cancelled."
        self.write(("stopped: " if cancelled else "error: ") + text, "warning" if cancelled else "error")
        if hint and not cancelled:
            self.write("what to do: " + hint, "error")
        self.stage_text.set("Cancelled" if cancelled else "Failed")
        self.percent.set("")
        self.bar.configure(value=0)
        if cancelled:
            self.set_status("Cancelled. Files already written are kept; Build goes on from there.", "Hint.TLabel")
        else:
            self.set_status(text + ("  What to do: " + hint if hint else ""), "Bad.TLabel")
            messagebox.showerror(TITLE, text + ("\n\nWhat to do: " + hint if hint else ""))

    def succeed(self, result):
        self.package = result["package"]
        self.write("Generated files:", "good")
        for path, size in result["files"]:
            self.write("  %-9s %s" % ("%.2f GB" % (size / 1e9) if size >= 1e9 else "%.1f MB" % (size / 1e6)
                                      if size >= 1e5 else "%d B" % size, path), "good")
        for text in result["warnings"]:
            self.write(text, "warning")
        self.stage_text.set("Done")
        self.bar.configure(value=1000)
        self.percent.set("100%")
        on_card = os.path.splitdrive(self.package)[0] + os.sep in [r for r in self.drives.values()]
        self.set_status("Done and checked: %s. %s" % (self.package, (
            "The card is ready: eject it safely and put it in the console." if on_card else
            "Copy the 'switch' folder to the root of the SD card.")), "Good.TLabel")
        self.open_button.configure(state="normal")

    def set_status(self, text, style="TLabel"):
        self.status.set(text)
        self.status_label.configure(style=style)

    def open_output(self):
        if self.package and os.path.isdir(self.package):
            os.startfile(self.package)  # noqa: S606 (the folder this run made)

    # ----- the log -----
    def write(self, text, tag=None):
        if tag is None:
            low = text.lstrip().lower()
            tag = "error" if low.startswith("error") else "warning" if low.startswith("warning") else None
        stamp = datetime.datetime.now().strftime("%H:%M:%S ")
        self.log_lines.append(stamp + text)
        self.log.configure(state="normal")
        self.log.insert("end", stamp + text + "\n", tag or ())
        if int(self.log.index("end-1c").split(".")[0]) > 5000:
            self.log.delete("1.0", "1000.0")
        self.log.see("end")
        self.log.configure(state="disabled")

    def copy_log(self):
        self.root.clipboard_clear()
        self.root.clipboard_append("\n".join(self.log_lines) + "\n")
        self.set_status("Log copied to the clipboard (%d lines)." % len(self.log_lines), "Hint.TLabel")

    def save_log(self, path=None):
        path = path or filedialog.asksaveasfilename(
            title="Save the log", defaultextension=".txt", filetypes=[("Text", "*.txt")],
            initialfile="burnout-sd-maker-%s.txt" % datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
        if not path:
            return
        try:
            with open(path, "w", encoding="utf-8") as fh:
                fh.write("\n".join(self.log_lines) + "\n")
            self.set_status("Log saved: %s" % path, "Hint.TLabel")
        except OSError as error:
            messagebox.showerror(TITLE, "The log could not be saved: %s" % (error.strerror or error))

    # ----- the window's own clock -----
    def tick(self):
        if self.started and self.worker and self.worker.is_alive():
            self.time_text.set("Elapsed " + clock(time.time() - self.started))
        self.root.after(500, self.tick)

    def pump(self):
        try:
            for _ in range(400):
                item = self.queue.get_nowait()
                kind = item[0]
                if kind == "log":
                    self.write(item[1])
                elif kind == "stage":
                    _, index, count, name = item
                    self.stage_text.set("Stage %d of %d: %s" % (index, count, name))
                    self.write("Stage %d of %d: %s" % (index, count, name), "stage")
                    self.bar.stop()
                    self.bar.configure(mode="indeterminate")
                    self.bar.start(40)
                    self.percent.set("")
                    self.set_status(name)
                elif kind == "progress":
                    _, done, total, text = item
                    if total:                        # measured: bytes copied
                        self.bar.stop()
                        self.bar.configure(mode="determinate", value=1000 * done / total)
                        self.percent.set("%d%%" % (100 * done // total))
                    elif str(self.bar.cget("mode")) != "indeterminate":
                        self.bar.configure(mode="indeterminate")
                        self.bar.start(40)
                        self.percent.set("")
                    self.set_status(text)
                elif kind == "disc":
                    _, image, disc, text, hint = item
                    if image == self.image.get().strip():
                        self.disc = disc
                        self.disc_text.set(text + ("  What to do: " + hint if hint else ""))
                        self.disc_label.configure(style="Good.TLabel" if disc else "Bad.TLabel")
                    else:                            # the path changed while it was read
                        self.disc_path = None
                        self.check_image()
                elif kind == "done":
                    self.finish()
                    self.succeed(item[1])
                elif kind == "error":
                    self.finish()
                    self.fail(item[1], item[2])
        except queue.Empty:
            pass
        self.root.after(100, self.pump)

    def close(self):
        if self.worker and self.worker.is_alive():
            if not messagebox.askokcancel(TITLE, "A build is running. Cancel it and close?"):
                return
            self.job.cancel_event.set()
            self.worker.join(timeout=30)
        self.root.destroy()


def main():
    root = tk.Tk()
    app = App(root)
    if "--self-test" in sys.argv:
        app.toggle_advanced()
        app.nro_mode.set("build")
        app.nro_mode_changed()
        app.show_prereqs()
        app.dest.set(os.path.join(os.path.expanduser("~"), "sd test"))
        root.update()
        assert str(app.nro_box.cget("state")) == "disabled" and str(app.repo_entry.cget("state")) == "normal"
        assert "burnout-nx.nro" in app.layout_text.get()
        app.lock(True)
        assert str(app.go.cget("state")) == "disabled" and str(app.cancel.cget("state")) == "normal"
        app.lock(False)
        line = ("self-test: window built, %d log lines, %d locked inputs, steps %d px tall, window %dx%d"
                % (len(app.log_lines), len(app.inputs), app.steps_height, root.winfo_reqwidth(),
                   root.winfo_reqheight()))
        if os.environ.get("SD_MAKER_SELFTEST_OUT"):     # pythonw has no console: the launcher's test reads this file
            with open(os.environ["SD_MAKER_SELFTEST_OUT"], "w", encoding="utf-8") as fh:
                fh.write(line + "\n")
        elif sys.stdout:
            print(line)
        root.destroy()
        return 0
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())

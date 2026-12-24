"""Window of the image creator. (c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import os
import queue
import threading
import tkinter as tk
import traceback
from tkinter import filedialog, messagebox, ttk

from . import COPYRIGHT, VERSION, browser, build, demo, lang
from .lang import tr


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Doom 3 Dreamcast Image Creator")
        self.minsize(620, 560)
        self.messages: queue.Queue = queue.Queue()
        self.stop = threading.Event()
        self.running = False
        self.maps: list[str] = []
        self.missions: list[str] = []       # files the player added
        self.source, self.target = tk.StringVar(), tk.StringVar(value=os.path.join(os.path.expanduser("~"), "Doom3DC"))
        self.formats = {"gdi": tk.BooleanVar(value=True), "cdi": tk.BooleanVar(value=True),
                        "tracks": tk.BooleanVar(value=False)}
        self.keep = tk.BooleanVar(value=False)
        self.texts: list = []       # widget, English text
        f = ttk.Frame(self, padding=14)
        f.pack(fill="both", expand=True)
        f.columnconfigure(1, weight=1)
        self.label(ttk.Label(f, font=("TkDefaultFont", 16, "bold")), "Doom 3 and The Dark Mod for Dreamcast").grid(
            columnspan=2, sticky="w")
        self.language = ttk.Combobox(f, values=list(lang.NAMES.values()), state="readonly", width=9)
        self.language.set(lang.NAMES[lang.current])
        self.language.bind("<<ComboboxSelected>>", self.switch)
        self.language.grid(row=0, column=2, sticky="e")
        self.label(ttk.Label(f), "Makes a disc image from your own game data (full version, demo or The Dark Mod).").grid(
            columnspan=3, sticky="w", pady=(0, 10))
        for row, (text, var, pick) in enumerate((("Game data", self.source, self.pick_source),
                                                 ("Output folder", self.target, self.pick_target)), 2):
            self.label(ttk.Label(f), text).grid(row=row, sticky="w", pady=3)
            ttk.Entry(f, textvariable=var).grid(row=row, column=1, sticky="ew", padx=6)
            self.label(ttk.Button(f, command=pick), "Choose …").grid(row=row, column=2, sticky="e")
        extra = ttk.Frame(f)
        extra.grid(row=4, column=1, columnspan=2, sticky="ew", padx=(6, 0))
        self.fetch = self.label(ttk.Button(extra, command=self.start_demo), "Download the free Doom 3 demo …")
        self.fetch.pack(side="left")
        self.web = self.label(ttk.Button(extra, command=self.start_browser), "Make a browser disc")
        self.web.pack(side="right")
        box = self.label(ttk.LabelFrame(f, padding=8), "Output")
        box.grid(row=5, columnspan=3, sticky="ew", pady=8)
        for key, text in (("gdi", "GDI: for emulators and optical drive emulators (GDEMU, MODE)"),
                          ("cdi", "CDI: for burning to a CD-R (80 minutes)"),
                          ("tracks", "Separate CD tracks: for burning with cdrecord/wodim")):
            self.label(ttk.Checkbutton(box, variable=self.formats[key]), text).pack(anchor="w")
        self.label(ttk.Checkbutton(box, variable=self.keep),
                   "Keep intermediate files (makes the next run faster)").pack(anchor="w", pady=(6, 0))
        box = self.label(ttk.LabelFrame(f, padding=8), "Maps (none selected: all) or missions")
        box.grid(row=6, columnspan=3, sticky="nsew")
        self.add = self.label(ttk.Button(box, command=self.pick_missions, state="disabled"), "Add mission …")
        self.add.pack(side="bottom", anchor="w", pady=(6, 0))
        self.list = tk.Listbox(box, selectmode="extended", height=6, exportselection=False)
        self.list.pack(fill="both", expand=True)
        f.rowconfigure(6, weight=1)
        self.bar = ttk.Progressbar(f, maximum=1)
        self.bar.grid(row=7, columnspan=3, sticky="ew", pady=(10, 2))
        self.status = self.label(ttk.Label(f), "Ready")
        self.status.grid(row=8, columnspan=3, sticky="w")
        self.log = tk.Text(f, height=7, state="disabled", wrap="word")
        self.log.grid(row=9, columnspan=3, sticky="nsew", pady=6)
        f.rowconfigure(9, weight=1)
        ttk.Label(f, text=f"{COPYRIGHT}   ·   Version {VERSION}   ·   GPL v3").grid(row=10, columnspan=2, sticky="w")
        self.button = self.label(ttk.Button(f, command=self.start), "Create image")
        self.button.grid(row=10, column=2, sticky="e")
        self.protocol("WM_DELETE_WINDOW", self.close)
        self.after(100, self.poll)

    def label(self, widget, text):
        """sets a text that follows the language"""
        self.texts = [t for t in self.texts if t[0] is not widget] + [(widget, text)]
        widget["text"] = tr(text)
        return widget

    def switch(self, _event=None):
        lang.use(next(k for k, v in lang.NAMES.items() if v == self.language.get()))
        self.language.selection_clear()
        for widget, text in self.texts:
            widget["text"] = tr(text)

    def pick_source(self):
        path = filedialog.askdirectory(title=tr("Folder with the game data"))
        if path:
            self.load(path)

    def load(self, path):
        try:
            self.source.set(build.find_game(path))
            self.maps = build.list_maps(self.source.get(), self.missions)
            tdm = build.is_tdm(self.source.get())
        except (build.DataError, OSError, ValueError) as e:
            messagebox.showerror("Doom 3 Dreamcast", str(e))
            return
        self.add["state"] = "normal" if tdm else "disabled"
        self.show_maps(self.maps[:1] if tdm else [])        # one mission makes one image

    def show_maps(self, selected):
        self.list.delete(0, "end")
        for i, m in enumerate(self.maps):
            self.list.insert("end", m.split("/", 1)[1])
            if m in selected:
                self.list.selection_set(i)
                self.list.see(i)

    def pick_missions(self):
        self.add_missions(filedialog.askopenfilenames(
            title=tr("Missions of The Dark Mod"), filetypes=[(tr("Missions"), "*.pk4 *.zip"), (tr("All files"), "*")]))

    def add_missions(self, paths):
        new = []
        for path in paths:
            try:
                newer = build.check_mission(path)
            except (build.DataError, OSError) as e:
                messagebox.showerror("Doom 3 Dreamcast", str(e))
                continue
            name = build.mission_name(path)
            if newer:
                messagebox.showwarning("Doom 3 Dreamcast", tr(
                    "Warning: {} asks for The Dark Mod {}. The port is based on 2.0, the mission may not work.", name, newer))
            self.missions = [m for m in self.missions if build.mission_name(m) != name] + [path]
            new.append("fms/" + name)
        if new:
            self.maps = build.list_maps(self.source.get(), self.missions)
            self.show_maps(new)

    def pick_target(self):
        path = filedialog.askdirectory(title=tr("Output folder"))
        if path:
            self.target.set(path)

    def start(self):
        if self.running:
            self.stop.set()
            self.label(self.status, "Cancelling …")
            return
        formats = [k for k, v in self.formats.items() if v.get()]
        if not self.source.get() or not self.target.get() or not formats:
            messagebox.showinfo("Doom 3 Dreamcast",
                                tr("Please choose the game data, an output folder and at least one output."))
            return
        args = (self.source.get(), self.target.get(), formats,
                [self.maps[i] for i in self.list.curselection()] or None, self.keep.get(),
                self.missions if str(self.add["state"]) == "normal" else [])
        self.begin(self.work, *args)

    def begin(self, work, *args):
        self.stop.clear()
        self.running = True
        self.fetch["state"] = self.web["state"] = "disabled"
        self.label(self.button, "Cancel")
        threading.Thread(target=self.guarded, args=(work, *args), daemon=True).start()

    def start_browser(self):
        formats = [k for k, v in self.formats.items() if v.get()]
        if not self.target.get() or not formats:
            messagebox.showinfo("Dreamcast", tr("Please choose an output folder and at least one output."))
            return
        self.begin(self.work_browser, self.target.get(), formats)

    def work_browser(self, target, formats):
        put = self.messages.put
        made = browser.build(target, formats, progress=lambda p, t: put(("progress", p, t)), cancelled=self.stop.is_set)
        put(("browser", tr("Done") + ":\n" + "\n".join(made)))

    def start_demo(self):
        path = filedialog.askdirectory(title=tr("Folder for the demo (1 GB of free space needed)"))
        if path:
            self.begin(self.work_demo, os.path.join(path, "Doom3Demo"))

    def work_demo(self, folder):
        put = self.messages.put

        def accept(text):
            answer: queue.Queue = queue.Queue()
            put(("licence", text, answer))
            while not self.stop.is_set():
                try:
                    return answer.get(timeout=.2)
                except queue.Empty:
                    pass
            return False
        put(("demo", demo.fetch(folder, accept, lambda p, t: put(("progress", p, t)), lambda t: put(("line", t)),
                                self.stop.is_set)))

    def ask_licence(self, text, answer):
        top = tk.Toplevel(self)
        top.title(tr("Licence of the demo"))
        top.transient(self)

        def close(yes):
            answer.put(yes)
            top.destroy()
        row = ttk.Frame(top, padding=8)
        row.pack(side="bottom", fill="x")
        ttk.Button(row, text=tr("Decline"), command=lambda: close(False)).pack(side="right")
        ttk.Button(row, text=tr("Accept"), command=lambda: close(True)).pack(side="right", padx=6)
        bar = ttk.Scrollbar(top)
        bar.pack(side="right", fill="y")
        box = tk.Text(top, wrap="word", width=90, height=28, yscrollcommand=bar.set)
        box.insert("end", text)
        box["state"] = "disabled"
        box.pack(fill="both", expand=True)
        bar["command"] = box.yview
        top.protocol("WM_DELETE_WINDOW", lambda: close(False))
        return top

    def work(self, *args):
        *args, missions = args
        put = self.messages.put
        warnings = []

        def line(text):
            put(("line", text))
            if text.startswith(tr("Warning:")):
                warnings.append(text)
        made = build.build(*args, progress=lambda p, t: put(("progress", p, t)), line=line,
                           cancelled=self.stop.is_set, missions=missions)
        put(("done", tr("Done") + ":\n" + "\n".join(made + warnings)))

    def guarded(self, work, *args):
        put = self.messages.put
        try:
            work(*args)
        except build.Cancelled:
            put(("cancelled",))
        except (build.DataError, OSError) as e:
            put(("error", str(e)))
        except Exception as e:
            put(("line", traceback.format_exc()))
            put(("error", tr("Unexpected error: {}", e)))

    def poll(self):
        while not self.messages.empty():
            kind, *rest = self.messages.get()
            if kind == "progress":
                self.bar["value"], self.status["text"] = rest[0], f"{rest[1]} ({rest[0]:.0%})"
                continue
            if kind == "licence":
                self.licence = self.ask_licence(*rest)
                continue
            if kind != "cancelled":
                self.log["state"] = "normal"
                self.log.insert("end", rest[0] + "\n")
                self.log.see("end")
                self.log["state"] = "disabled"
            if kind != "line":
                self.running = False
                self.fetch["state"] = self.web["state"] = "normal"
                self.label(self.button, "Create image")
                self.label(self.status, {"done": "Done", "demo": "Done", "browser": "Done", "error": "Error", "cancelled": "Cancelled"}[kind])
                if kind == "done":
                    messagebox.showinfo("Doom 3 Dreamcast",
                                        rest[0] + "\n\n" + tr("Only for you: the image contains game data."))
                elif kind == "browser":
                    messagebox.showinfo("Dreamcast", rest[0])
                elif kind == "demo":
                    self.load(rest[0])
                elif kind == "error":
                    messagebox.showerror("Doom 3 Dreamcast", rest[0])
        self.after(100, self.poll)

    def close(self):
        if not self.running or messagebox.askokcancel("Doom 3 Dreamcast", tr("Cancel the build and quit?")):
            self.stop.set()
            self.destroy()

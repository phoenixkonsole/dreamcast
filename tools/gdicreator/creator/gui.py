"""Window of the image creator. (c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import os
import queue
import threading
import tkinter as tk
import traceback
from tkinter import filedialog, messagebox, ttk

from . import COPYRIGHT, VERSION, build


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Doom 3 Dreamcast Image Creator")
        self.minsize(620, 560)
        self.messages: queue.Queue = queue.Queue()
        self.stop = threading.Event()
        self.running = False
        self.maps: list[str] = []
        self.source, self.target = tk.StringVar(), tk.StringVar(value=os.path.join(os.path.expanduser("~"), "Doom3DC"))
        self.formats = {"gdi": tk.BooleanVar(value=True), "cdi": tk.BooleanVar(value=True),
                        "tracks": tk.BooleanVar(value=False)}
        self.keep = tk.BooleanVar(value=False)
        f = ttk.Frame(self, padding=14)
        f.pack(fill="both", expand=True)
        f.columnconfigure(1, weight=1)
        ttk.Label(f, text="Doom 3 für Dreamcast", font=("TkDefaultFont", 16, "bold")).grid(columnspan=3, sticky="w")
        ttk.Label(f, text="Erstellt aus deinen eigenen Spieldaten (Vollversion oder Demo) ein Disc-Image.").grid(
            columnspan=3, sticky="w", pady=(0, 10))
        for row, (label, var, pick) in enumerate((("Spieldaten", self.source, self.pick_source),
                                                  ("Zielordner", self.target, self.pick_target)), 2):
            ttk.Label(f, text=label).grid(row=row, sticky="w", pady=3)
            ttk.Entry(f, textvariable=var).grid(row=row, column=1, sticky="ew", padx=6)
            ttk.Button(f, text="Auswählen …", command=pick).grid(row=row, column=2)
        box = ttk.LabelFrame(f, text="Ausgabe", padding=8)
        box.grid(row=4, columnspan=3, sticky="ew", pady=8)
        for key, text in (("gdi", "GDI: für Emulatoren und Laufwerksersatz (GDEMU, MODE)"),
                          ("cdi", "CDI: zum Brennen auf CD-R (80 Minuten)"),
                          ("tracks", "Einzelne CD-Tracks: zum Brennen mit cdrecord/wodim")):
            ttk.Checkbutton(box, text=text, variable=self.formats[key]).pack(anchor="w")
        ttk.Checkbutton(box, text="Zwischendateien behalten (nächster Lauf geht schneller)",
                        variable=self.keep).pack(anchor="w", pady=(6, 0))
        box = ttk.LabelFrame(f, text="Karten (keine Auswahl: alle)", padding=8)
        box.grid(row=5, columnspan=3, sticky="nsew")
        self.list = tk.Listbox(box, selectmode="extended", height=6, exportselection=False)
        self.list.pack(fill="both", expand=True)
        f.rowconfigure(5, weight=1)
        self.bar = ttk.Progressbar(f, maximum=1)
        self.bar.grid(row=6, columnspan=3, sticky="ew", pady=(10, 2))
        self.status = ttk.Label(f, text="Bereit")
        self.status.grid(row=7, columnspan=3, sticky="w")
        self.log = tk.Text(f, height=7, state="disabled", wrap="word")
        self.log.grid(row=8, columnspan=3, sticky="nsew", pady=6)
        f.rowconfigure(8, weight=1)
        ttk.Label(f, text=f"{COPYRIGHT}   ·   Version {VERSION}   ·   GPL v3").grid(row=9, columnspan=2, sticky="w")
        self.button = ttk.Button(f, text="Image erstellen", command=self.start)
        self.button.grid(row=9, column=2, sticky="e")
        self.protocol("WM_DELETE_WINDOW", self.close)
        self.after(100, self.poll)

    def pick_source(self):
        path = filedialog.askdirectory(title="Ordner mit den Doom-3-Daten")
        if path:
            self.load(path)

    def load(self, path):
        try:
            self.source.set(build.find_game(path))
            self.maps = build.list_maps(self.source.get())
        except (build.DataError, OSError, ValueError) as e:
            messagebox.showerror("Doom 3 Dreamcast", str(e))
            return
        self.list.delete(0, "end")
        for m in self.maps:
            self.list.insert("end", m.split("/", 1)[1])

    def pick_target(self):
        path = filedialog.askdirectory(title="Zielordner")
        if path:
            self.target.set(path)

    def start(self):
        if self.running:
            self.stop.set()
            self.status["text"] = "Wird abgebrochen …"
            return
        formats = [k for k, v in self.formats.items() if v.get()]
        if not self.source.get() or not self.target.get() or not formats:
            messagebox.showinfo("Doom 3 Dreamcast", "Bitte Spieldaten, Zielordner und mindestens eine Ausgabe wählen.")
            return
        args = (self.source.get(), self.target.get(), formats,
                [self.maps[i] for i in self.list.curselection()] or None, self.keep.get())
        self.stop.clear()
        self.running = True
        self.button["text"] = "Abbrechen"
        threading.Thread(target=self.work, args=args, daemon=True).start()

    def work(self, *args):
        put = self.messages.put
        try:
            made = build.build(*args, progress=lambda p, t: put(("progress", p, t)), line=lambda s: put(("line", s)),
                               cancelled=self.stop.is_set)
            put(("done", "Fertig:\n" + "\n".join(made)))
        except build.Cancelled:
            put(("cancelled",))
        except (build.DataError, OSError) as e:
            put(("error", str(e)))
        except Exception as e:
            put(("line", traceback.format_exc()))
            put(("error", f"Unerwarteter Fehler: {e}"))

    def poll(self):
        while not self.messages.empty():
            kind, *rest = self.messages.get()
            if kind == "progress":
                self.bar["value"], self.status["text"] = rest[0], f"{rest[1]} ({rest[0]:.0%})"
                continue
            if kind != "cancelled":
                self.log["state"] = "normal"
                self.log.insert("end", rest[0] + "\n")
                self.log.see("end")
                self.log["state"] = "disabled"
            if kind != "line":
                self.running = False
                self.button["text"] = "Image erstellen"
                self.status["text"] = {"done": "Fertig", "error": "Fehler", "cancelled": "Abgebrochen"}[kind]
                if kind == "done":
                    messagebox.showinfo("Doom 3 Dreamcast", rest[0] + "\n\nNur für dich: Das Image enthält Spieldaten.")
                elif kind == "error":
                    messagebox.showerror("Doom 3 Dreamcast", rest[0])
        self.after(100, self.poll)

    def close(self):
        if not self.running or messagebox.askokcancel("Doom 3 Dreamcast", "Erstellung abbrechen und beenden?"):
            self.stop.set()
            self.destroy()

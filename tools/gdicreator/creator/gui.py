"""Window of the image creator: a page with all games, and one page for each.
(c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import inspect
import os
import queue
import subprocess
import sys
import threading
import tkinter as tk
import traceback
import webbrowser
from dataclasses import dataclass, field as part, replace
from tkinter import filedialog, messagebox, ttk

from . import COPYRIGHT, VERSION, build, catalog, games, lang, qrx
from .lang import tr
from .widgets import ACCENT, BACK, BAD, CARD, FIELD, GOOD, LINE, SOFT, TEXT, Bar, Button, Choice, Look, Scrolled, field, follow, label

TITLE = "Dreamcast Disc Creator"
SUPPORT = "https://www.patreon.com/cw/arescomputer"
GAP, TILE = 18, 270         # between the cards, and how wide one is at least


def outside(command):
    """starts a program of the system, with its libraries and not those packed into this one"""
    env = dict(os.environ)
    if "LD_LIBRARY_PATH_ORIG" in env:
        env["LD_LIBRARY_PATH"] = env["LD_LIBRARY_PATH_ORIG"]
    elif getattr(sys, "frozen", False):
        env.pop("LD_LIBRARY_PATH", None)
    try:
        subprocess.Popen(command, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except OSError:
        messagebox.showinfo(TITLE, command[-1])         # no such program: at least the address


@dataclass
class Plan:
    """what the player has chosen for a game; stays while the window is open"""
    own: bool = False                                   # a folder of the player instead of the download
    bare: bool = False                                  # neither, only what belongs to the game
    folder: str = ""
    known: str = ""                                     # the folder that maps belongs to
    maps: list = part(default_factory=list)
    chosen: list = part(default_factory=list)
    missions: list = part(default_factory=list)         # files the player added
    items: list = part(default_factory=list)            # QRX OS One: system, path
    homepage: str = ""
    fonts: str = ""                                     # PSPonDC: folder with those of the player


class App(tk.Tk):
    def __init__(self):
        if sys.platform == "win32":                     # else Windows enlarges a small picture of the window
            import contextlib
            import ctypes
            with contextlib.suppress(AttributeError, OSError):
                ctypes.windll.shcore.SetProcessDpiAwareness(1)
        super().__init__()
        self.title(TITLE)
        self.configure(bg=BACK)
        self.look = look = Look(self)
        width, height = min(look.px(1240), self.winfo_screenwidth() - 40), min(look.px(820), self.winfo_screenheight() - 90)
        self.geometry(f"{width}x{height}")
        self.minsize(min(look.px(880), width), min(look.px(560), height))
        self.messages: queue.Queue = queue.Queue()
        self.stop = threading.Event()
        self.running: str | None = None                 # key of what is being made
        self.entries = catalog.entries()
        self.plans = {e.key: Plan() for e in self.entries}
        self.entry: catalog.Entry | None = None         # whose page is open, None: all
        self.scroll = 0.0
        self.results: list[str] = []
        self.state_text, self.done = ("Ready", ()), 0.0
        self.target = tk.StringVar(value=os.path.join(os.path.expanduser("~"), "DreamcastDiscs"))
        self.formats = {"gdi": tk.BooleanVar(value=True), "cdi": tk.BooleanVar(value=True), "tracks": tk.BooleanVar(value=False)}
        self.keep = tk.BooleanVar(value=False)
        self.frame = self.log = None
        self.lines: list[str] = []
        self.details = False
        for name in ("<MouseWheel>", "<Button-4>", "<Button-5>"):
            self.bind_all(name, self.wheel)
        self.bind("<Escape>", lambda _: self.show(None))
        self.protocol("WM_DELETE_WINDOW", self.close)
        self.draw()
        self.timer = self.after(100, self.poll)

    # ---------------------------------------------------------------- frame
    def draw(self):
        """everything anew, also after another language was chosen"""
        look = self.look
        if self.frame:
            self.frame.destroy()
        self.frame = tk.Frame(self, bg=BACK)
        self.frame.pack(fill="both", expand=True)
        head = tk.Frame(self.frame, bg=BACK, padx=look.px(24), pady=look.px(14))
        head.pack(fill="x")
        label(head, look, TITLE, "large").pack(side="left")
        label(head, look, f"  {VERSION}", "small", SOFT).pack(side="left", pady=(look.px(4), 0))
        for code, name in reversed(lang.NAMES.items()):
            b = Button(head, look, name, lambda code=code: self.speak(code), "plain" if code == lang.current else "quiet")
            b.pack(side="right", padx=(look.px(4), 0))
        Button(head, look, tr("Buy me a coffee, coke or pizza"), self.support).pack(side="right", padx=(0, look.px(16)))
        self.foot = tk.Frame(self.frame, bg=CARD)
        self.foot.pack(side="bottom", fill="x")
        self.draw_foot()
        self.page = None
        self.draw_page()

    def support(self):
        """the page where players can support the project, in the browser"""
        if sys.platform == "linux":
            outside(["xdg-open", SUPPORT])
        else:
            webbrowser.open(SUPPORT)

    def draw_foot(self):
        look = self.look
        for child in self.foot.winfo_children():
            child.destroy()
        inner = tk.Frame(self.foot, bg=CARD, padx=look.px(24), pady=look.px(12))
        inner.pack(fill="x")
        inner.columnconfigure(0, weight=1)
        self.status = label(inner, look, "")
        self.status.grid(row=0, column=0, sticky="ew")
        self.bar = Bar(inner, look)
        self.bar.grid(row=1, column=0, sticky="ew", pady=(look.px(8), 0))
        side = tk.Frame(inner, bg=CARD)
        side.grid(row=0, column=1, rowspan=2, padx=(look.px(20), 0))
        self.button = Button(side, look, tr("Create disc"), self.start, "main", big=True)
        self.button.pack(side="right")
        self.open = Button(side, look, tr("Open folder"), self.open_folder, big=True)
        self.more = Button(side, look, tr("Hide details") if self.details else tr("Details"), self.toggle, "quiet", big=True)
        self.more.pack(side="right", padx=look.px(8))
        self.log = tk.Text(self.foot, height=9, state="disabled", wrap="word", bg=FIELD, fg=SOFT, relief="flat", bd=look.px(12),
                           highlightthickness=0, font=look.fonts["small"])
        self.write("\n".join(self.lines))
        if self.details:
            self.log.pack(fill="x")
        self.show_state()

    def show_state(self):
        """status line and buttons"""
        text, values = self.state_text
        self.status["text"] = text.format(*values) if values else tr(text)
        self.status["fg"] = {"Done": GOOD, "Error": BAD}.get(text, TEXT)
        if self.results and not self.running:
            self.status["text"] += ": " + ", ".join(os.path.basename(os.path.dirname(p)) if p.endswith("disc.gdi") else
                                                    os.path.basename(p) for p in self.results)
        self.bar.set(self.done if self.running or text == "Done" else 0)
        if self.running:
            self.button.show(tr("Cancel"), "plain")
        elif self.entry and self.entry.key == "tdm" and not self.plans["tdm"].own:
            self.button.show(tr("Download"), "main")
        else:
            self.button.show(tr("Create disc"), "main")
        if self.running or self.entry:
            self.button.pack(side="right", before=self.more)
        else:
            self.button.pack_forget()
        if self.results and not self.running:
            self.open.pack(side="right", before=self.more, padx=(self.look.px(8), 0))
        else:
            self.open.pack_forget()

    def speak(self, code):
        lang.use(code)
        self.draw()

    def toggle(self):
        self.details = not self.details
        self.more.show(tr("Hide details") if self.details else tr("Details"))
        if self.details:
            self.log.pack(fill="x")
            self.log.see("end")
        else:
            self.log.pack_forget()

    def write(self, text):
        self.log["state"] = "normal"
        self.log.insert("end", text + "\n" if text else "")
        self.log.see("end")
        self.log["state"] = "disabled"

    def wheel(self, event):
        widget = event.widget
        if not self.page or isinstance(widget, str) or widget.winfo_toplevel() is not self or \
                isinstance(widget, (tk.Listbox, tk.Text, ttk.Treeview)):
            return
        if event.num in (4, 5):
            steps = -12 if event.num == 4 else 12
        else:                                           # macOS counts lines, Windows 120 for one step
            steps = -event.delta * 3 if sys.platform == "darwin" else -event.delta // 10
        self.page.wheel(steps)

    # ---------------------------------------------------------------- pages
    def show(self, entry: catalog.Entry | None):
        if entry is self.entry:
            return
        if self.entry is None:
            self.scroll = self.page.canvas.yview()[0]
        self.entry = entry
        if not self.running:
            self.results, self.state_text = [], ("Ready", ())
        self.draw_page()
        self.show_state()

    def draw_page(self):
        if self.page:
            self.page.destroy()
        self.page = Scrolled(self.frame, self.look)
        self.page.pack(fill="both", expand=True)
        if self.entry:
            self.draw_entry(self.page.inner, self.entry)
        else:
            self.draw_library(self.page.inner)
            self.after_idle(lambda page=self.page: page.winfo_exists() and page.canvas.yview_moveto(self.scroll))

    def draw_library(self, page):
        look = self.look
        page["padx"], page["pady"] = look.px(24), look.px(4)
        top = tk.Frame(page, bg=BACK)
        top.pack(fill="x")
        label(top, look, tr("What do you want to play?"), "title").pack(side="left")
        Button(top, look, tr("I have a folder with game data …"), self.pick_any).pack(side="right")
        self.groups = []
        for group, name, note in catalog.GROUPS:
            chosen = [e for e in self.entries if e.group == group]
            if not chosen:
                continue
            label(page, look, tr(name), "large").pack(fill="x", pady=(look.px(20), 0))
            label(page, look, tr(note), "small", SOFT).pack(fill="x", pady=(0, look.px(10)))
            grid = tk.Frame(page, bg=BACK)
            grid.pack(fill="x")
            self.groups.append((grid, chosen))
        tk.Frame(page, bg=BACK, height=look.px(16)).pack()
        label(page, look, f"{COPYRIGHT}   ·   GPL v3   ·   " + tr("Tested in the Flycast emulator, not on a real Dreamcast."), "small", SOFT).pack(
            fill="x", pady=(0, look.px(14)))
        self.columns = 0
        # The width of the window counts, never that of the page: before the window is there, the page is as wide
        # as its cards, and those would be made after their own width again and again (on a Mac for ever)
        self.page.canvas.bind("<Configure>", lambda e: self.arrange(e.width - 2 * look.px(24)), add="+")

    def arrange(self, width):
        """as many cards beside each other as the window has room for"""
        look, gap = self.look, self.look.px(GAP)
        columns = max(2, (width + gap) // (look.px(TILE) + gap))
        tile = (width + gap) // columns - gap
        if (columns, tile) == self.columns or tile < 50:
            return
        self.columns = columns, tile
        for grid, entries in self.groups:
            for child in grid.winfo_children():
                child.destroy()
            for i, entry in enumerate(entries):
                self.card(grid, entry, tile).grid(row=i // columns, column=i % columns, sticky="nsew",
                                                  padx=(0, gap if i % columns < columns - 1 else 0), pady=(0, gap))

    def card(self, parent, entry, width):
        look = self.look
        card = tk.Frame(parent, bg=CARD, cursor="hand2", takefocus=1, highlightthickness=look.px(1), highlightbackground=LINE,
                        highlightcolor=ACCENT)
        inside = round(width / look.factor) - 14
        parts = [tk.Label(card, bg=CARD, bd=0, image=look.shot(entry.picture, inside, round(inside * .6), CARD))]
        parts[0].pack(padx=look.px(6), pady=(look.px(6), 0))
        parts.append(label(card, look, self.name(entry.key), "bold", wraplength=look.px(inside - 12)))
        parts[1].pack(fill="x", padx=look.px(12), pady=(look.px(8), 0))
        parts.append(label(card, look, tr(entry.short), "small", SOFT, wraplength=look.px(inside - 12)))
        parts[2].pack(fill="x", padx=look.px(12), pady=(look.px(2), look.px(12)))

        def light(on):
            for part_ in (card, *parts):
                part_["bg"] = "#272b35" if on else CARD
        for part_ in (card, *parts):
            part_.bind("<ButtonRelease-1>", lambda _: self.show(entry))
        for key in ("<Return>", "<space>"):
            card.bind(key, lambda _: self.show(entry))
        card.bind("<Enter>", lambda _: light(True))
        card.bind("<Leave>", lambda _: light(False))
        return card

    def draw_entry(self, page, entry):
        look, plan = self.look, self.plans[entry.key]
        page["padx"], page["pady"] = look.px(24), look.px(4)
        Button(page, look, "‹ " + tr("All games"), lambda: self.show(None), "quiet").pack(anchor="w", pady=(0, look.px(8)))
        top = tk.Frame(page, bg=BACK)
        top.pack(fill="x")
        top.columnconfigure(1, weight=1)
        tk.Label(top, bg=BACK, bd=0, image=look.shot(entry.picture, 400, 300, BACK)).grid(row=0, column=0, sticky="n")
        side = tk.Frame(top, bg=BACK)
        side.grid(row=0, column=1, sticky="nsew", padx=(look.px(24), 0))
        follow(label(side, look, self.name(entry.key), "title")).pack(fill="x")
        follow(label(side, look, tr(entry.text), colour=SOFT)).pack(fill="x", pady=(look.px(4), look.px(14)))
        if entry.group != catalog.SYSTEM or entry.own:
            follow(label(side, look, tr("Tested in the Flycast emulator, not on a real Dreamcast."), "small", SOFT)).pack(side="bottom", fill="x")
        if entry.own:
            self.draw_source(self.box(side, tr("Game data"), 0), entry, plan)
        elif entry.key == "browser":
            box = self.box(side, tr("Home page"), 0)
            self.homepage = tk.StringVar(value=plan.homepage)
            self.homepage.trace_add("write", lambda *_: setattr(plan, "homepage", self.homepage.get()))
            field(box, look, self.homepage).pack(fill="x")
            follow(label(box, look, tr("Leave this empty for the start page with search and bookmarks."), "small", SOFT)).pack(
                fill="x", pady=(look.px(4), 0))
        if entry.key == "psp":
            self.draw_fonts(self.box(page, tr("Fonts of your own PSP (optional)")), plan)
        if entry.lists and plan.own and plan.maps:
            self.draw_list(self.box(page, tr(entry.lists)), entry, plan)
        if entry.key == "qrx":
            self.draw_programs(self.box(page, tr("Programs for the disc")))
        self.draw_output(self.box(page, tr("Disc")), entry)

    def draw_fonts(self, box, plan):
        look = self.look
        row = tk.Frame(box, bg=CARD)
        row.pack(fill="x")
        self.fonts = tk.StringVar(value=plan.fonts)
        self.fonts.trace_add("write", lambda *_: setattr(plan, "fonts", self.fonts.get()))

        def choose():
            path = filedialog.askdirectory(title=tr("Fonts of your own PSP (optional)"))
            if path:
                self.fonts.set(path)
        Button(row, look, tr("Choose …"), choose).pack(side="right", padx=(look.px(8), 0))
        field(row, look, self.fonts).pack(side="left", fill="x", expand=True)
        follow(label(box, look, tr("Folder with ltn0.pgf and so on, from flash0:/font of your own PSP. Free fonts take the place of what is missing. "
                                   "Do not pass on a disc with them."), "small", SOFT)).pack(fill="x", pady=(look.px(4), 0))

    def box(self, parent, title, space=18):
        """a part of a page with a heading"""
        look = self.look
        outer = tk.Frame(parent, bg=CARD, padx=look.px(18), pady=look.px(14))
        outer.pack(fill="x", pady=(look.px(space), 0))
        label(outer, look, title, "large").pack(fill="x", pady=(0, look.px(8)))
        inner = tk.Frame(outer, bg=CARD)
        inner.pack(fill="both", expand=True)
        return inner

    def draw_source(self, box, entry, plan):
        look = self.look
        way = tk.StringVar(value="own" if plan.own else "bare" if plan.bare or not entry.size else "load")

        def change():
            plan.own, plan.bare = way.get() == "own", way.get() == "bare"
            if plan.own and not plan.folder:
                self.pick(entry)
            if self.entry is entry:
                self.draw_page()
                self.show_state()
        what = tr("Download the free demos ({})") if entry.bare else tr("Download the free game ({})") \
            if entry.group == catalog.FREE else tr("Download the free demo ({})")
        size = f"{entry.size} MB" if entry.size < 1000 else f"{entry.size / 1000:.1f} GB".replace(".", "," if lang.current == "de" else ".")
        note = tr("From a public archive, checked and never run.")
        if entry.space:
            note += " " + tr("Needs {} of free space.", entry.space.replace(".", "," if lang.current == "de" else "."))
        if entry.size:
            Choice(box, look, way, what.format(size), note, "load", change).pack(fill="x")
        if entry.bare:
            Choice(box, look, way, tr(entry.alone or "Only what belongs to the game"), "", "bare", change).pack(fill="x", pady=(look.px(8), 0))
        Choice(box, look, way, tr("Use my own disc image") if entry.files else tr("Use my own folder"), tr(entry.own), "own", change).pack(fill="x", pady=(look.px(8), 0))
        if plan.own:
            row = tk.Frame(box, bg=CARD)
            row.pack(fill="x", padx=(look.px(26), 0), pady=(look.px(8), 0))
            self.folder = tk.StringVar(value=plan.folder)
            self.folder.trace_add("write", lambda *_: setattr(plan, "folder", self.folder.get()))
            Button(row, look, tr("Choose …"), lambda: self.pick(entry)).pack(side="right", padx=(look.px(8), 0))
            field(row, look, self.folder).pack(side="left", fill="x", expand=True)

    def draw_list(self, box, entry, plan):
        look = self.look
        tdm = entry.key == "tdm"
        note = tr("One mission makes one image.") if tdm else tr("Select none for all of them.")
        label(box, look, note, "small", SOFT).pack(fill="x", pady=(0, look.px(8)))
        if tdm:
            Button(box, look, tr("Add mission …"), self.pick_missions).pack(side="bottom", anchor="w", pady=(look.px(8), 0))
        row = tk.Frame(box, bg=CARD)
        row.pack(fill="both", expand=True)
        bar = ttk.Scrollbar(row)
        self.list = tk.Listbox(row, selectmode="extended", height=min(8, max(3, len(plan.maps))), exportselection=False, bg=FIELD,
                               fg=TEXT, relief="flat", bd=look.px(6), highlightthickness=1, highlightbackground=LINE,
                               highlightcolor=ACCENT, selectbackground=ACCENT, selectforeground="white", activestyle="none",
                               font=look.fonts["normal"], yscrollcommand=bar.set)
        bar["command"] = self.list.yview
        if len(plan.maps) > 8:
            bar.pack(side="right", fill="y")
        self.list.pack(side="left", fill="both", expand=True)
        for i, name in enumerate(plan.maps):
            self.list.insert("end", name.split("/", 1)[-1])
            if name in plan.chosen:
                self.list.selection_set(i)
                self.list.see(i)
        self.list.bind("<<ListboxSelect>>", lambda _: setattr(plan, "chosen", [plan.maps[i] for i in self.list.curselection()]))

    def draw_programs(self, box):
        look = self.look
        follow(label(box, look, tr("Programs for the disc. Files, folders and archives (.zip, .lha) go to the folders Windows, Amiga and "
                                   "Linux."), "small", SOFT)).pack(fill="x", pady=(0, look.px(8)))
        row = tk.Frame(box, bg=CARD)
        row.pack(side="bottom", fill="x", pady=(look.px(8), 0))
        Button(row, look, tr("Add files …"), self.pick_programs).pack(side="left")
        Button(row, look, tr("Add folder …"), self.pick_program_folder).pack(side="left", padx=look.px(8))
        Button(row, look, tr("Remove"), self.remove_programs, "quiet").pack(side="left")
        for system, name in reversed(qrx.SYSTEMS.items()):
            Button(row, look, name, lambda s=system: self.move_programs(s), "quiet").pack(side="right")
        label(row, look, tr("Put into"), "small", SOFT).pack(side="right", padx=look.px(6))
        self.programs = ttk.Treeview(box, columns=("folder", "path"), show="headings", height=5)
        for name, text, width in ("folder", tr("Folder"), 100), ("path", tr("Program"), 500):
            self.programs.heading(name, text=text, anchor="w")
            self.programs.column(name, width=look.px(width), stretch=name == "path")
        self.programs.pack(fill="both", expand=True)
        self.show_programs()

    def draw_output(self, box, entry):
        look = self.look
        row = tk.Frame(box, bg=CARD)
        row.pack(fill="x", pady=(0, look.px(12)))
        label(row, look, tr("Output folder")).pack(side="left", padx=(0, look.px(12)))
        Button(row, look, tr("Choose …"), self.pick_target).pack(side="right", padx=(look.px(8), 0))
        field(row, look, self.target).pack(side="left", fill="x", expand=True)
        row = tk.Frame(box, bg=CARD)
        row.pack(fill="x")
        for i, (key, text, note) in enumerate((
                ("gdi", "GDI", tr("for emulators and optical drive emulators (GDEMU, MODE)")),
                ("cdi", "CDI", tr("for burning to a CD-R (80 minutes)")),
                ("tracks", tr("Separate CD tracks"), tr("for burning with cdrecord/wodim")))):
            row.columnconfigure(i, weight=1)
            Choice(row, look, self.formats[key], text, note).grid(row=0, column=i, sticky="nw", padx=(0, look.px(12)))
        if entry.keep:
            Choice(box, look, self.keep, tr("Keep intermediate files (makes the next run faster)")).pack(fill="x", pady=(look.px(12), 0))

    # ---------------------------------------------------------------- choices of the player
    def pick_any(self):
        path = filedialog.askdirectory(title=tr("Folder with the game data"))
        if path:
            self.take(path)

    def pick(self, entry):
        path = filedialog.askopenfilename(title=tr(entry.own), filetypes=[(tr("Disc images"), entry.files), (tr("All files"), "*")]) \
            if entry.files else filedialog.askdirectory(title=tr(entry.own))
        if path:
            self.take(path)
        elif not self.plans[entry.key].folder:
            self.plans[entry.key].own = False
            self.draw_page()
            self.show_state()

    def take(self, path) -> bool:
        """finds out which game is in a folder and opens its page"""
        try:
            game, found = games.detect(path)
            if game:
                key, maps = game.__name__.rsplit(".", 1)[-1], game.list_maps(found)
            else:
                found = build.find_game(path)
                key = "tdm" if build.is_tdm(found) else "doom3"
                maps = build.list_maps(found, self.plans["tdm"].missions if key == "tdm" else [])
        except (build.DataError, OSError, ValueError) as e:
            messagebox.showerror(TITLE, str(e))
            return False
        entry = next((e for e in self.entries if e.key == key), None)
        if not entry:
            return False
        plan = self.plans[key]
        plan.own, plan.bare, plan.folder, plan.known, plan.maps = True, False, found, found, maps
        plan.chosen = maps[:1] if key == "tdm" else []          # one mission makes one image
        if self.entry is entry:
            self.draw_page()
        self.show(entry)
        self.show_state()
        return True

    def pick_missions(self):
        self.add_missions(filedialog.askopenfilenames(
            title=tr("Missions of The Dark Mod"), filetypes=[(tr("Missions"), "*.pk4 *.zip"), (tr("All files"), "*")]))

    def add_missions(self, paths):
        plan, new = self.plans["tdm"], []
        for path in paths:
            try:
                newer = build.check_mission(path)
            except (build.DataError, OSError) as e:
                messagebox.showerror(TITLE, str(e))
                continue
            name = build.mission_name(path)
            if newer:
                messagebox.showwarning(TITLE, tr(
                    "Warning: {} asks for The Dark Mod {}. The port is based on 2.0, the mission may not work.", name, newer))
            plan.missions = [m for m in plan.missions if build.mission_name(m) != name] + [path]
            new.append("fms/" + name)
        if new:
            plan.maps, plan.chosen = build.list_maps(plan.folder, plan.missions), new
            self.draw_page()

    def pick_target(self):
        path = filedialog.askdirectory(title=tr("Output folder"))
        if path:
            self.target.set(path)

    def show_programs(self):
        self.programs.delete(*self.programs.get_children())
        for i, (system, path) in enumerate(self.plans["qrx"].items):
            self.programs.insert("", "end", iid=str(i), values=(qrx.SYSTEMS[system], path))

    def add_programs(self, paths):
        items = self.plans["qrx"].items
        for path in paths:
            try:
                system = qrx.examine(qrx.load(path)[1])[0]
            except (build.DataError, OSError) as e:
                messagebox.showerror("QRX OS One", str(e))
                continue
            if not system:
                messagebox.showerror("QRX OS One", tr("There is no program for Windows, the Amiga or Linux in {}.", os.path.basename(path)))
            elif (system, path) not in items:
                items.append((system, path))
        self.show_programs()

    def pick_programs(self):
        self.add_programs(filedialog.askopenfilenames(title=tr("Programs and archives")))

    def pick_program_folder(self):
        path = filedialog.askdirectory(title=tr("Folder with a program"))
        if path:
            self.add_programs([path])

    def remove_programs(self):
        chosen, plan = {int(i) for i in self.programs.selection()}, self.plans["qrx"]
        plan.items = [item for n, item in enumerate(plan.items) if n not in chosen]
        self.show_programs()

    def move_programs(self, system):
        chosen, items = self.programs.selection(), self.plans["qrx"].items
        for i in chosen:
            items[int(i)] = system, items[int(i)][1]
        self.show_programs()
        self.programs.selection_set(chosen)

    # ---------------------------------------------------------------- making the disc
    def start(self):
        if self.running:
            self.stop.set()
            self.state_text = "Cancelling …", ()
            self.show_state()
            return
        entry = self.entry
        plan = self.plans[entry.key]
        formats = [k for k, v in self.formats.items() if v.get()]
        if not self.target.get() or not formats:
            messagebox.showinfo(TITLE, tr("Please choose an output folder and at least one output."))
            return
        if plan.own and plan.folder != plan.known:              # the folder was typed
            if not self.take(plan.folder) or self.entry is not entry:
                return
        self.stop.clear()
        self.running, self.results, self.lines, self.used = entry.key, [], [], plan.own or not plan.bare and entry.size > 0
        self.log["state"] = "normal"
        self.log.delete("1.0", "end")
        self.log["state"] = "disabled"
        self.state_text, self.done = ("Starting …", ()), 0.0
        self.show_state()
        threading.Thread(target=self.guarded, args=(entry, replace(plan), self.target.get(), formats, self.keep.get()), daemon=True).start()

    def work(self, entry, plan, target, formats, keep):
        """in a thread of its own; talks to the window through self.messages only"""
        put, first, warnings = self.messages.put, 0.0, []

        def line(text):
            put(("line", text))
            if text.startswith(tr("Warning:")):
                warnings.append(text)

        def progress(done, text):
            put(("progress", first + (1 - first) * done, text))
        more = {"progress": progress, "cancelled": self.stop.is_set}
        module, source, key = entry.module, plan.folder if plan.own else "", entry.key
        if key == "browser":
            made = module.build(target, formats, plan.homepage, **more)
        elif key == "qrx":
            made = module.build(target, formats, plan.items, line=line, **more)
        else:
            if entry.folder and not source:                     # what is downloaded is a folder like that of a player
                def accept(text):
                    return self.accept(text, tr("Licence of The Dark Mod") if key == "tdm" else tr("Licence of the demo"))
                share = 1 if key == "tdm" else .6
                source = module.fetch(target if key == "sam" else os.path.join(target, entry.folder), accept,
                                      lambda done, text: put(("progress", share * done, text)), line, self.stop.is_set)
                put(("fetched", key, source))
                if key == "tdm":
                    put(("done", [], []))
                    return
                first = share
            if key in ("doom3", "tdm"):
                made = build.build(source, target, formats, plan.chosen or None, keep, line=line, missions=plan.missions, **more)
            else:
                if not plan.bare and "accept" in inspect.signature(module.build).parameters:
                    more["accept"] = lambda text: self.accept(text, tr("Licence of the demo"))
                if key == "psp":
                    more["fonts"] = plan.fonts.strip()
                made = module.build(source, target, formats, plan.chosen or None, line=line, **more)
        put(("done", made, warnings))

    def guarded(self, entry, *args):
        put = self.messages.put
        try:
            self.work(entry, *args)
        except build.Cancelled:
            put(("cancelled",))
        except (build.DataError, OSError) as e:
            put(("error", str(e)))
        except Exception as e:
            put(("line", traceback.format_exc()))
            text = tr("Unexpected error: {}", e)
            if entry.key in ("doom3", "tdm"):
                text += "\n" + tr("Please send the file {} from the output folder.", build.LOG)
            put(("error", text))

    def accept(self, text, title):
        """shows a licence, called by the thread that works"""
        answer: queue.Queue = queue.Queue()
        self.messages.put(("licence", text, answer, title))
        while not self.stop.is_set():
            try:
                return answer.get(timeout=.2)
            except queue.Empty:
                pass
        return False

    def ask_licence(self, text, answer, title):
        look = self.look
        top = tk.Toplevel(self, bg=CARD)
        top.title(title)
        top.transient(self)

        def close(yes):
            answer.put(yes)
            top.destroy()
        row = tk.Frame(top, bg=CARD, padx=look.px(18), pady=look.px(14))
        row.pack(side="bottom", fill="x")
        Button(row, look, tr("Accept"), lambda: close(True), "main").pack(side="right")
        Button(row, look, tr("Decline"), lambda: close(False)).pack(side="right", padx=look.px(8))
        label(top, look, title, "large").pack(fill="x", padx=look.px(18), pady=look.px(14))
        bar = ttk.Scrollbar(top)
        bar.pack(side="right", fill="y")
        box = tk.Text(top, wrap="word", width=90, height=26, yscrollcommand=bar.set, bg=FIELD, fg=TEXT, relief="flat", bd=look.px(14),
                      highlightthickness=0, font=look.fonts["normal"])
        box.insert("end", text)
        box["state"] = "disabled"
        box.pack(fill="both", expand=True)
        bar["command"] = box.yview
        top.protocol("WM_DELETE_WINDOW", lambda: close(False))
        return top

    def poll(self):
        while not self.messages.empty():
            kind, *rest = self.messages.get()
            if kind == "progress":
                if not self.stop.is_set():
                    self.done, self.state_text = rest[0], ("{} · {} ({:.0%})", (self.name(self.running), rest[1], rest[0]))
                    self.status["text"] = self.state_text[0].format(*self.state_text[1])
                    self.bar.set(self.done)
            elif kind == "licence":
                self.licence = self.ask_licence(*rest)
            elif kind == "line":
                self.lines.append(rest[0])
                self.write(rest[0])
            elif kind == "fetched":
                self.fetched(*rest)
            else:
                self.finished(kind, *rest)
        self.timer = self.after(100, self.poll)

    def name(self, key):
        return tr("Web browser") if key == "browser" else next((e.name for e in self.entries if e.key == key), "")

    def fetched(self, key, folder):
        """from now on the download is a folder of the player"""
        plan = self.plans[key]
        game = games.detect(folder)[0] if key == "sam" else build
        plan.own, plan.folder, plan.known, plan.maps = True, folder, folder, game.list_maps(folder)
        plan.chosen = plan.maps[:1] if key == "tdm" else []
        if self.entry and self.entry.key == key:
            self.draw_page()

    def finished(self, kind, made=None, warnings=()):
        key, self.running = self.running, None
        if kind == "error":
            self.lines.append(made)
            self.write(made)
        elif kind == "done":
            self.results = made
            for path in made:
                self.lines.append(path)
                self.write(path)
        self.state_text = {"done": "Done", "error": "Error", "cancelled": "Cancelled"}[kind], ()
        if kind == "done" and not made:
            self.state_text = "Downloaded. Now choose the missions.", ()
        self.show_state()
        if kind == "error":
            messagebox.showerror(TITLE, made)
        elif kind == "done" and made:
            note = {"browser": "", "dullsville": "", "spaltzeit": "", "stuntrally": "", "torcs": "", "redline": "" if not self.used else tr("Only for you: the image contains game data."),
                    "sodium": "" if not self.used else tr("Only for you: the image contains game data."),
                    "saturn": "" if not self.used else tr("Only for you: the image contains game data."),
                    **dict.fromkeys(("qrx", "neogeo", "nintendont", "pcecd", "psp"), tr("Only pass on images with software that you may pass on."))}.get(
                        key, tr("Only for you: the image contains game data."))
            text = "\n\n".join(["\n".join(made), *warnings, *([note] if note else [])])
            messagebox.showinfo(TITLE, text)

    def open_folder(self):
        folder = self.target.get()
        if sys.platform == "win32":
            os.startfile(folder)
        else:
            outside(["open" if sys.platform == "darwin" else "xdg-open", folder])

    def close(self):
        if not self.running or messagebox.askokcancel(TITLE, tr("Cancel the build and quit?")):
            self.stop.set()
            self.destroy()

    def destroy(self):
        self.after_cancel(self.timer)
        super().destroy()

"""The look of the window: dark, flat, with round corners. (c) 2026 Pascal Papara. GPL v3.

Tk draws buttons in the style of the system, in other colours on every one.
These here are labels with a picture, so they look alike everywhere.
"""

from __future__ import annotations

import base64
import io
import tkinter as tk
from tkinter import font, ttk

from PIL import Image, ImageDraw

BACK, CARD, FIELD, LINE = "#14161b", "#1e2129", "#12141a", "#343946"
TEXT, SOFT, ACCENT, HOVER, GOOD, BAD = "#f3f4f6", "#a3aab8", "#f26a1b", "#ff8237", "#59c98b", "#ff7b72"


def photo(image: Image.Image) -> tk.PhotoImage:
    data = io.BytesIO()
    image.save(data, "PNG")
    return tk.PhotoImage(data=base64.b64encode(data.getvalue()))


def rounded(size, radius, fill, line=None) -> Image.Image:
    big = Image.new("RGBA", (size[0] * 4, size[1] * 4))
    ImageDraw.Draw(big).rounded_rectangle((0, 0, big.width - 1, big.height - 1), radius * 4, fill, line, 4 if line else 0)
    return big.resize(size, Image.LANCZOS)


class Look:
    """sizes, letters and pictures; one per window"""

    def __init__(self, root: tk.Tk):
        self.root = root
        self.factor = max(1.0, root.winfo_fpixels("1i") / 96)
        family = font.nametofont("TkDefaultFont").actual("family")
        base = 13 if root.tk.call("tk", "windowingsystem") == "aqua" else 10
        self.fonts = {name: font.Font(root, family=family, size=round(base * size), weight=weight) for name, size, weight in (
            ("small", .9, "normal"), ("normal", 1, "normal"), ("bold", 1, "bold"), ("large", 1.25, "bold"), ("title", 1.9, "bold"))}
        self.pictures: dict = {}
        style = ttk.Style(root)
        style.theme_use("clam")
        for side in ("Vertical", "Horizontal"):
            style.configure(side + ".TScrollbar", troughcolor=BACK, background=LINE, bordercolor=BACK, lightcolor=LINE,
                            darkcolor=LINE, arrowcolor=SOFT, gripcount=0)
            style.layout(side + ".TScrollbar", [(side + ".Scrollbar.trough", {"sticky": "nswe", "children": [
                (side + ".Scrollbar.thumb", {"expand": "1", "sticky": "nswe"})]})])        # without arrows
            style.map(side + ".TScrollbar", background=[("disabled", BACK), ("active", SOFT)],
                      **{part: [("disabled", BACK)] for part in ("lightcolor", "darkcolor")})
        style.configure("Treeview", background=FIELD, fieldbackground=FIELD, foreground=TEXT, bordercolor=LINE, lightcolor=FIELD,
                        darkcolor=FIELD, borderwidth=1,
                        rowheight=self.px(24), font=self.fonts["normal"])
        style.configure("Treeview.Heading", background=CARD, foreground=SOFT, relief="flat", font=self.fonts["small"])
        style.map("Treeview", background=[("selected", ACCENT)], foreground=[("selected", "white")])
        style.map("Treeview.Heading", background=[("active", CARD)])

    def px(self, n: float) -> int:
        return round(n * self.factor)

    def picture(self, key, make) -> tk.PhotoImage:
        if key not in self.pictures:
            self.pictures[key] = photo(make())
        return self.pictures[key]

    def shot(self, path: str, width: int, height: int, back: str) -> tk.PhotoImage:
        """a screenshot, cut to the shape and with round corners"""
        size = self.px(width), self.px(height)

        def make():
            result = Image.new("RGB", size, back)
            try:
                with Image.open(path) as file:
                    image = file.convert("RGB")
            except OSError:
                image = Image.new("RGB", size, LINE)
            part = min(image.width / size[0], image.height / size[1])
            w, h = size[0] * part, size[1] * part
            x, y = (image.width - w) / 2, (image.height - h) / 2
            image = image.resize(size, Image.LANCZOS, (max(x, 0), max(y, 0), min(x + w, image.width), min(y + h, image.height)))
            result.paste(image, (0, 0), rounded(size, self.px(8), "white").getchannel("A"))
            return result
        return self.picture((path, size, back), make)


class Button(tk.Label):
    """kinds: main, plain, quiet"""
    COLOURS = {"main": (ACCENT, HOVER, "white"), "plain": (LINE, "#454c5c", TEXT), "quiet": (None, LINE, SOFT)}

    def __init__(self, parent, look: Look, text, command, kind="plain", big=False):
        super().__init__(parent, bg=parent["bg"], bd=0, compound="center", font=look.fonts["bold" if kind == "main" else "normal"],
                         takefocus=1, highlightthickness=1, highlightbackground=parent["bg"], highlightcolor=ACCENT)
        self.look, self.command, self.kind, self.big = look, command, kind, big
        self.on, self.over = True, False
        self.bind("<Enter>", lambda _: self.draw(True))
        self.bind("<Leave>", lambda _: self.draw(False))
        self.bind("<ButtonRelease-1>", self.press)
        self.bind("<Return>", self.press)
        self.bind("<space>", self.press)
        self.show(text)

    def show(self, text, kind=None):
        self.kind = kind or self.kind
        self["text"] = text
        self.draw(self.over)

    def enable(self, on: bool):
        self.on = on
        self["takefocus"] = int(on)
        self.draw(self.over)

    def draw(self, over):
        self.over = over
        look, (normal, active, ink) = self.look, self.COLOURS[self.kind]
        colour = (active if over else normal) if self.on else (None if self.kind == "quiet" else "#262a34")
        letters = self["font"]
        size = (font.Font(font=letters).measure(self["text"]) + look.px(36 if self.big else 24), look.px(42 if self.big else 32))
        self["image"] = look.picture((size, colour, self["bg"]), lambda: rounded(size, look.px(8), colour) if colour
                                     else Image.new("RGBA", size))
        self["fg"] = ink if self.on else "#5c6373"
        self["cursor"] = "hand2" if self.on else ""

    def press(self, event=None):
        inside = event is None or event.type != tk.EventType.ButtonRelease or (
            0 <= event.x < self.winfo_width() and 0 <= event.y < self.winfo_height())
        if self.on and inside:
            self.command()


class Choice(tk.Frame):
    """One line to tick: a box, or a circle when value is given. With a second line for what it means."""

    def __init__(self, parent, look: Look, variable, text, note="", value=None, command=None):
        super().__init__(parent, bg=parent["bg"])
        self.look, self.variable, self.value, self.command = look, variable, value, command
        self.on = True
        self.mark = tk.Label(self, bg=self["bg"], bd=0, takefocus=1, highlightthickness=1, highlightbackground=self["bg"],
                             highlightcolor=ACCENT)
        self.mark.grid(row=0, column=0, sticky="n", padx=(0, look.px(8)), pady=look.px(1))
        parts = [self.mark, tk.Label(self, bg=self["bg"], fg=TEXT, text=text, font=look.fonts["normal"], anchor="w")]
        parts[1].grid(row=0, column=1, sticky="w")
        if note:
            parts.append(tk.Label(self, bg=self["bg"], fg=SOFT, text=note, font=look.fonts["small"], anchor="w", justify="left"))
            parts[2].grid(row=1, column=1, sticky="ew")
            follow(parts[2])
        self.columnconfigure(1, weight=1)
        for part in parts:
            part.bind("<Button-1>", self.press)
            part["cursor"] = "hand2"
        self.mark.bind("<space>", self.press)
        self.mark.bind("<Return>", self.press)
        trace = variable.trace_add("write", lambda *_: self.draw())
        self.bind("<Destroy>", lambda e: variable.trace_remove("write", trace) if e.widget is self else None)
        self.draw()

    def draw(self):
        side = self.look.px(16)
        chosen = self.variable.get() == self.value if self.value is not None else bool(self.variable.get())

        def make():
            image = rounded((side, side), side / 2 if self.value is not None else side / 4, ACCENT if chosen else FIELD,
                            ACCENT if chosen else SOFT)
            if chosen:
                big = image.resize((side * 4, side * 4))
                draw = ImageDraw.Draw(big)
                if self.value is not None:
                    draw.ellipse([side * 4 * v for v in (.3, .3, .7, .7)], "white")
                else:
                    draw.line([(side * 4 * x, side * 4 * y) for x, y in ((.24, .52), (.43, .7), (.77, .32))], "white",
                              max(1, side // 2), "curve")
                image = big.resize((side, side), Image.LANCZOS)
            return image
        self.mark["image"] = self.look.picture(("mark", side, chosen, self.value is not None), make)

    def press(self, _event=None):
        if self.on:
            self.variable.set(self.value if self.value is not None else not self.variable.get())
            if self.command:
                self.command()


class Bar(tk.Frame):
    """how far it is: a thin line"""

    def __init__(self, parent, look: Look):
        super().__init__(parent, bg=LINE, height=look.px(4))
        self.part = tk.Frame(self, bg=ACCENT)

    def set(self, value: float):
        if value > 0:
            self.part.place(relwidth=min(value, 1), relheight=1)
        else:
            self.part.place_forget()


class Scrolled(tk.Frame):
    """a page that can be higher than the window: put the content into .inner"""

    def __init__(self, parent, look: Look):
        super().__init__(parent, bg=BACK)
        self.canvas = tk.Canvas(self, bg=BACK, bd=0, highlightthickness=0, yscrollincrement=look.px(4))
        self.bar = ttk.Scrollbar(self, command=self.canvas.yview)
        self.canvas["yscrollcommand"] = self.bar.set
        # Always there, only not to be seen when all fits. If it came and went, the width of the page
        # would depend on its height and the other way round, and the two could chase each other for ever.
        self.bar.pack(side="right", fill="y")
        self.canvas.pack(side="left", fill="both", expand=True)
        self.inner = tk.Frame(self.canvas, bg=BACK)
        self.item = self.canvas.create_window(0, 0, window=self.inner, anchor="nw")
        self.inner.bind("<Configure>", lambda _: self.canvas.configure(scrollregion=self.canvas.bbox("all")))
        self.canvas.bind("<Configure>", lambda e: self.canvas.itemconfigure(self.item, width=e.width))

    def wheel(self, steps):
        if self.canvas.yview() != (0.0, 1.0):
            self.canvas.yview_scroll(steps, "units")


def field(parent, look: Look, variable) -> tk.Entry:
    return tk.Entry(parent, textvariable=variable, bg=FIELD, fg=TEXT, insertbackground=TEXT, relief="flat", bd=look.px(6),
                    highlightthickness=1, highlightbackground=LINE, highlightcolor=ACCENT, font=look.fonts["normal"],
                    disabledbackground=FIELD, disabledforeground=SOFT, selectbackground=ACCENT, selectforeground="white")


def label(parent, look: Look, text, letters="normal", colour=TEXT, **more) -> tk.Label:
    return tk.Label(parent, bg=parent["bg"], fg=colour, text=text, font=look.fonts[letters], anchor="w", justify="left", bd=0, **more)


def follow(widget: tk.Label, space=0):
    """breaks the lines of a label where its place ends"""
    widget.bind("<Configure>", lambda e: widget.configure(wraplength=max(80, e.width - space)))
    return widget

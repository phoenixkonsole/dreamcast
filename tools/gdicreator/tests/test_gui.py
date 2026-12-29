"""the window, with games that only pretend to work"""
import gc
import os
import sys
import time

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_creator  # noqa: E402,F401  (sets the path)

from creator import build, catalog, games, lang  # noqa: E402

tkinter = pytest.importorskip("tkinter")


@pytest.fixture
def app(tmp_path, monkeypatch):
    from creator import gui
    said = []
    for kind in ("showinfo", "showerror", "showwarning"):
        monkeypatch.setattr(gui.messagebox, kind, lambda title, text, kind=kind: said.append((kind, text)))
    lang.use("en")
    try:
        window = gui.App()
    except tkinter.TclError as e:
        pytest.skip(str(e))
    window.said = said
    window.target.set(str(tmp_path / "out"))
    gc.disable()        # there is no main loop: only this thread may delete what belongs to Tk
    yield window
    window.stop.set()
    window.destroy()
    del window
    gc.enable()
    gc.collect()
    lang.use("en")


def entry(app, key):
    return next(e for e in app.entries if e.key == key)


def wait(app, done=None):
    end = time.time() + 20
    while not (done() if done else app.running is None):
        assert time.time() < end
        app.update()
        time.sleep(.01)
    app.update()


def texts(widget):
    return [w["text"] for w in [widget, *widget.winfo_children()] if "text" in w.keys()] + [
        t for w in widget.winfo_children() for t in texts(w)]


def test_every_page_in_every_language(app):
    for code in lang.NAMES:
        app.speak(code)
        app.update()
        assert {app.name(e.key) for e in app.entries} <= set(texts(app.page))
        for e in app.entries:
            app.show(e)
            app.update()
            assert app.name(e.key) in texts(app.page) and lang.tr(e.text) in texts(app.page)
        app.show(None)


def test_cards_are_laid_out_once(app, monkeypatch):
    from creator import gui
    widths, arrange = [], gui.App.arrange
    monkeypatch.setattr(gui.App, "arrange", lambda self, width: widths.append(width) or len(widths) < 20 and arrange(self, width))
    for code in lang.NAMES:
        widths.clear()
        app.speak(code)
        app.update()
        assert 1 <= len(widths) <= 3 and len(set(widths)) <= 2, widths
        assert all(grid.winfo_children() for grid, _ in app.groups)


def test_width_of_a_page_does_not_depend_on_its_height(app):
    """else the cards are laid out again and again, on a Mac for ever"""
    app.update()
    page = app.page
    before = page.canvas.winfo_width()
    assert before < page.winfo_width() and page.canvas.yview() != (0.0, 1.0)
    for child in page.inner.winfo_children()[1:]:
        child.pack_forget()
    app.update()
    assert page.canvas.yview() == (0.0, 1.0) and page.canvas.winfo_width() == before


def test_support_opens_the_page_in_the_browser(app, monkeypatch):
    from creator import gui
    opened = []
    monkeypatch.setattr(gui.webbrowser, "open", opened.append)
    monkeypatch.setattr(gui, "outside", lambda command: opened.append(command[-1]))
    for code, text in (("en", "Buy me a coffee, coke or pizza"), ("de", "Spendier mir Kaffee, Cola oder Pizza")):
        app.speak(code)
        app.update()
        head = app.frame.winfo_children()[0]
        next(b for b in head.winfo_children() if b["text"] == text).press()
    assert opened == [gui.SUPPORT] * 2


def test_every_game_has_a_module_and_a_picture():
    for e in catalog.entries():
        assert callable((build if e.key in ("doom3", "tdm") else e.module).build)
        assert not e.folder or callable(e.module.fetch)
        assert os.path.isfile(e.picture), e.picture
    assert {g.__name__.rsplit(".", 1)[-1] for g in games.GAMES} <= {e.key for e in catalog.ENTRIES}


def test_licence_then_disc(app, monkeypatch):
    from creator import renegade
    seen = {}

    def make(source, target, formats, maps, progress, line, cancelled, accept):
        seen.update(source=source, formats=formats)
        if not accept("the terms"):
            raise build.Cancelled()
        progress(.5, "half")
        line("a line")
        return [os.path.join(target, "R_GDI", "disc.gdi"), os.path.join(target, "R.cdi")]
    monkeypatch.setattr(renegade, "build", make)
    app.show(entry(app, "renegade"))
    for answer in (False, True):
        app.start()
        assert app.running == "renegade"
        app.licence = None
        wait(app, lambda: app.licence)
        assert any("Licence of the demo" in t for t in texts(app.licence))
        next(b for b in every(app.licence) if getattr(b, "command", None) and b["text"] == ("Accept" if answer else "Decline")).press()
        wait(app)
    assert seen == {"source": "", "formats": ["gdi", "cdi"]}
    assert app.status["text"] == "Done: R_GDI, R.cdi" and app.lines[0] == "a line"
    assert len(app.said) == 1 and "contains game data" in app.said[0][1]


def every(widget):
    for child in widget.winfo_children():
        yield child
        yield from every(child)


def test_downloads_become_a_folder(app, tmp_path, monkeypatch):
    from creator import demo, tdm
    made = []
    monkeypatch.setattr(demo, "fetch", lambda folder, *_: folder)
    monkeypatch.setattr(tdm, "fetch", lambda folder, *_: folder)
    monkeypatch.setattr(build, "list_maps", lambda folder, missions=(): ["maps/game/a", "maps/game/b"])
    monkeypatch.setattr(build, "build", lambda *args, **more: made.append(args) or ["x.cdi"])
    app.show(entry(app, "doom3"))
    app.start()
    wait(app)
    folder = os.path.join(str(tmp_path / "out"), "Doom3Demo")
    assert made == [(folder, str(tmp_path / "out"), ["gdi", "cdi"], None, False)]
    assert app.plans["doom3"].own and app.list.get(0, "end") == ("game/a", "game/b")
    app.show(entry(app, "tdm"))         # here a mission has to be chosen first
    assert app.button["text"] == "Download"
    app.start()
    wait(app)
    assert len(made) == 1 and app.button["text"] == "Create disc" and app.plans["tdm"].chosen == ["maps/game/a"]
    app.start()
    wait(app)
    assert made[1][3] == ["maps/game/a"]


def test_folder_finds_its_game(app, tmp_path, monkeypatch):
    assert not app.take(str(tmp_path)) and app.said[0][0] == "showerror" and app.entry is None
    monkeypatch.setattr(games, "detect", lambda path: (games.sam, path))
    monkeypatch.setattr(games.sam, "list_maps", lambda path: ["Levels/One", "Levels/Two"])
    assert app.take(str(tmp_path)) and app.entry.key == "sam"
    app.update()
    app.list.selection_set(1)
    app.list.event_generate("<<ListboxSelect>>")
    app.update()
    assert app.plans["sam"].chosen == ["Levels/Two"]


def test_error(app, monkeypatch):
    from creator import browser

    def fail(*_, **__):
        raise build.DataError("no such page")
    monkeypatch.setattr(browser, "build", fail)
    app.show(entry(app, "browser"))
    app.start()
    wait(app)
    assert app.said == [("showerror", "no such page")] and app.status["text"] == "Error"


def test_programs_for_qrx(app, tmp_path):
    amiga = tmp_path / "tool"
    amiga.write_bytes(b"\0\0\3\xf3" + bytes(40))
    app.show(entry(app, "qrx"))
    app.add_programs([str(amiga)])
    assert app.plans["qrx"].items == [("amiga", str(amiga))]
    app.programs.selection_set("0")
    app.move_programs("linux")
    assert app.plans["qrx"].items == [("linux", str(amiga))]
    app.remove_programs()
    assert not app.plans["qrx"].items


def test_demos_or_only_the_game(app, tmp_path, monkeypatch):
    from creator import redline
    seen = []
    monkeypatch.setattr(redline, "build", lambda source, target, formats, maps, accept=None, **_: seen.append((source, bool(accept))) or ["r.cdi"])
    app.show(entry(app, "redline"))
    for text in ("Download the free demos (24 MB)", "Only what belongs to the game"):
        app.update()
        next(w for w in every(app) if type(w).__name__ == "Choice" and any(getattr(c, "keys", None) and "text" in c.keys() and c["text"] == text
                                                                          for c in w.winfo_children())).press()
        app.start()
        wait(app)
    assert seen == [("", True), ("", False)]
    assert "contains game data" in app.said[0][1] and "contains game data" not in app.said[1][1]


def test_own_game_with_optional_folder(app, tmp_path, monkeypatch):
    from creator import sodium
    seen = []
    monkeypatch.setattr(sodium, "build", lambda source, target, formats, maps, **_: seen.append(source) or ["s.cdi"])
    app.show(entry(app, "sodium"))
    app.update()
    assert not any("Download" in t for t in texts(app.page))
    app.start()
    wait(app)
    assert seen == [""] and "contains game data" not in app.said[0][1]

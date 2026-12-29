"""The settings files of Racer: names, values and nested groups; one group can be based on another.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations


class Ini(dict):
    """a group; values are texts, groups are Ini. Names keep the order of the file"""

    def at(self, path: str, default=None):
        here = self
        for part in path.split("."):
            if not isinstance(here, Ini) or part not in here:
                return default
            here = here[part]
        return here

    def text(self, path, default=""):
        v = self.at(path)
        v = v.get("=") if isinstance(v, Ini) else v
        return v if isinstance(v, str) else default

    def num(self, path, default=0.0):
        try:
            return float(self.text(path).split()[0])
        except (IndexError, ValueError):
            return default

    def int(self, path, default=0):
        return int(self.num(path, default))

    def nums(self, path, count, default=0.0):
        out = []
        for word in self.text(path).split()[:count]:
            try:
                out.append(float(word))
            except ValueError:
                break
        return out + [default] * (count - len(out))

    def vec(self, path):
        return [self.num(f"{path}.{k}") for k in "xyz"]


def _copy(tree):
    return Ini((k, _copy(v) if isinstance(v, Ini) else v) for k, v in tree.items())


def parse(data: bytes) -> Ini:
    root = Ini()
    stack, last = [root], None
    own = {}                                            # names a group has set itself: the first one counts
    for line in data.decode("latin-1").replace("\t", " ").splitlines():
        line = line.split(";", 1)[0].strip()
        if not line:
            continue
        if line != "{" and line.endswith("{") and "=" not in line:
            last, line = line[:-1].strip(), "{"
        if line == "{":
            group = Ini()
            if last is not None:
                name, _, base = last.partition("~")
                old = stack[-1].get(name)
                if isinstance(old, Ini):                # also one that is based on another, see below
                    group = old
                elif old:
                    group["="] = old                    # a value and a group in one
                stack[-1][name] = group
            stack.append(group)
            last = None
        elif line == "}":
            if len(stack) > 1:
                stack.pop()
            last = None
        else:
            name, eq, value = line.partition("=")
            last = name.strip()
            if eq:
                mine = own.setdefault(id(stack[-1]), set())
                if last not in mine:
                    stack[-1][last] = value.strip()
                    mine.add(last)
            elif "~" in last:
                name, _, base = (w.strip() for w in last.partition("~"))
                source = next((s.at(base) for s in reversed(stack) if isinstance(s.at(base), Ini)), None)
                if source is not None:
                    stack[-1][name] = _copy(source)
    return root


def write(tree: Ini, depth=0) -> str:
    """The way the program of version 0.5 can read it: it stumbles over tabs, over comments behind names
    and over what later versions allow."""
    out, gap = [], " " * depth
    for name, v in tree.items():
        if name == "=":
            continue
        if isinstance(v, Ini):
            out.append(f"{gap}{name}{'=' + v['='] if '=' in v else ''}\n{gap}{{\n{write(v, depth + 1)}{gap}}}\n")
        else:
            out.append(f"{gap}{name}={v}\n")
    return "".join(out)

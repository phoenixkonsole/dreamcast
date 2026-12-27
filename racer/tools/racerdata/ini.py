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
    for line in data.decode("latin-1").replace("\t", " ").splitlines():
        line = line.split(";", 1)[0].strip()
        if not line:
            continue
        if line == "{":
            group = Ini()
            if last is not None:
                name, _, base = last.partition("~")
                old = stack[-1].get(name)
                if base:
                    source = next((s[base] for s in reversed(stack) if isinstance(s.get(base), Ini)), None)
                    group = _copy(source) if source is not None else group
                elif isinstance(old, Ini):
                    group = old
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
                stack[-1][last] = value.strip()
    return root

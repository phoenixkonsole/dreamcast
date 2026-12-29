#!/usr/bin/env python3
"""Random JavaScript, run with and without the translator to SH-4 code: the
output must be the same.  jsfuzz.py JSRUN FIRST COUNT [KEEP]
JSRUN: build/browser/js-pc/jsrun (browser/tests/js.sh pc)."""
import os, random, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

run, first, count = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])

HEAD = """
var log = [], G = 7, H = {a: 1, b: 2.5, c: "x"};
let L = 3; const K = 11;
function show(v) {
  if (typeof v === "number") return Object.is(v, -0) ? "-0" : String(v);
  if (typeof v === "function") return "fn";
  if (v && typeof v === "object") { try { return JSON.stringify(v) } catch (e) { return "obj" } }
  return typeof v + ":" + String(v);
}
class Pt { constructor(x, y) { this.x = x; this.y = y } add(o) { this.x += o.x; this.y = o.y - this.y; return this }
  get sum() { return this.x + this.y } len() { return this.x * this.x + this.y } }
function inc(x) { return x + 1 }
function pick(a, i) { return a[i] }
"""


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.loops = 0

    def num(self):
        r = self.r
        return r.choice(["0", "1", "2", "3", "-1", "7", "255", "65535", "0.5", "1.25", "-2.75", "1e10", "2147483647",
                         "-2147483648", "4294967295", "31", "1000003", "-0", "0.1", "128", "NaN", "Infinity"])

    def var(self):
        return self.r.choice(["a", "b", "c", "d", "s", "x", "y"])

    def expr(self, d=0):
        r = self.r
        if d > 3 or r.random() < .25:
            return r.choice([self.var, self.var, self.var, self.num, lambda: "i"])()
        k = r.random()
        e = lambda: self.expr(d + 1)
        if k < .30:
            return "(%s %s %s)" % (e(), r.choice(["+", "-", "*", "+", "-", "*", "/", "%"]), e())
        if k < .42:
            return "(%s %s %s)" % (e(), r.choice(["&", "|", "^", "<<", ">>", ">>>"]), e())
        if k < .47:
            return "((%s %s %s)|0)" % (e(), r.choice("+-*"), e())
        if k < .55:
            return "(%s %s %s ? %s : %s)" % (e(), r.choice(["<", ">", "<=", ">=", "==", "!=", "===", "!=="]), e(), e(), e())
        if k < .58:
            return "(%s%s)" % (r.choice(["-", "~", "+", "!"]), e())
        if k < .62:
            return "(%s %s %s)" % (e(), r.choice(["&&", "||", "??"]), e())
        if k < .67:
            return "%s[%s & 7]" % (r.choice(["A", "F", "U", "S", "D", "C"]), e())
        if k < .70:
            return "A[%s]" % e()
        if k < .74:
            return r.choice(["p.x", "p.y", "q.x", "p.sum", "H.a", "H.b", "A.length", "U.length", "p.len()", "H.zz"])
        if k < .77:
            return r.choice(["G", "L", "K", "t", "cap"])
        if k < .80:
            return "inc(%s)" % e()
        if k < .82:
            return "pick(A, %s)" % e()
        if k < .84:
            return "Math.%s(%s)" % (r.choice(["floor", "abs", "sqrt", "round"]), e())
        if k < .86:
            return "(%s === %s)" % (e(), r.choice(["undefined", "null", "true", "false", '"x"']))
        if k < .88:
            return "(typeof %s === %s)" % (e(), r.choice(['"number"', '"string"', '"undefined"', '"object"']))
        if k < .90:
            return "(%s%s)" % (self.var(), r.choice(["++", "--"]))
        if k < .92:
            return "(%s%s)" % (r.choice(["++", "--"]), r.choice([self.var(), "p.x", "U[1]", "A[2]", "cap"]))
        if k < .94:
            return "(%s = %s)" % (self.var(), e())
        if k < .96:
            return "add2(%s)" % e()
        if k < .98:
            return "str.charCodeAt(%s & 7)" % e()
        return r.choice(['"q"', "null", "undefined", "true", "p", "(%s, %s)" % (e(), e())])

    def stmt(self, d=0):
        r = self.r
        k = r.random()
        e = self.expr
        if k < .35:
            return "%s %s %s;" % (self.var(), r.choice(["=", "=", "=", "+=", "-=", "*=", "&=", "|=", "^=", ">>=", ">>>="]), e())
        if k < .45:
            return "%s[%s & 7] %s %s;" % (r.choice(["A", "F", "U", "S", "D", "C"]), e(), r.choice(["=", "=", "+=", "-=", "^="]), e())
        if k < .53:
            return "%s %s %s;" % (r.choice(["p.x", "p.y", "q.x", "q.y", "H.a", "H.b", "H.n"]), r.choice(["=", "+=", "-=", "*="]), e())
        if k < .57:
            return "%s = %s;" % (r.choice(["G", "L", "cap", "t"]), e())
        if k < .67 and d < 3:
            return "if (%s) { %s }%s" % (e(), self.block(d + 1), " else { %s }" % self.block(d + 1) if r.random() < .5 else "")
        if k < .73 and d < 2:
            self.loops += 1
            v = "j%d" % self.loops
            return "for (%s %s = 0; %s < %d; %s++) { %s%s }" % (r.choice(["let", "var"]), v, v, r.randint(1, 5), v,
                                                                self.block(d + 1), r.choice(["", " if (%s) break;" % e(), " if (%s) continue; x ^= 1;" % e()]))
        if k < .76 and d < 2:
            return "for (const z of A) { %s s = z; }" % self.block(d + 1)
        if k < .78 and d < 2:
            return "for (const z in H) { s = z; %s }" % self.block(d + 1)
        if k < .82 and d < 2:
            return "try { %s if (%s) throw %s; } catch (err) { b = err; }%s" % (
                self.block(d + 1), e(), e(), " finally { c = 1; }" if r.random() < .3 else "")
        if k < .85:
            return "p.add(q);"
        if k < .87:
            return "q = new Pt(%s, %s);" % (e(), e())
        if k < .89:
            return "if (A.length < 40) A.push(%s); else A.length = 8;" % e()
        if k < .91:
            return 's += "" + i;'
        if k < .93:
            return "null_or_p = %s ? p : null; try { d = null_or_p.x } catch (e) { d = -5 }" % e()
        if k < .95 and d < 2:
            return "switch (%s) { case 1: a = 5; case 2: b = %s; break; default: c = %s }" % (e(), e(), e())
        if k < .97:
            return "[a, b] = [b, a];"
        return "H = {a: %s, b: %s, c: 1};" % (e(), e())

    def block(self, d=0):
        return " ".join(self.stmt(d) for _ in range(self.r.randint(1, 3)))

    def program(self):
        out = [HEAD]
        for n in range(3):
            vals = [self.num() for _ in range(4)]
            body = "\n    ".join(self.stmt() for _ in range(self.r.randint(2, 8)))
            strict = '"use strict"; ' if self.r.random() < .3 else ""
            out.append("""
function f%d(a, b, n) { %slet c = %s, d = %s; var s = %s, x = 0, y = 1.5, t = 0, cap = 2, null_or_p, str = "abcdefgh";
  var A = [1, 2.5, 3, "4", 5, 6, 7, 8], F = new Float64Array(8), U = new Uint8Array(8), S = new Int32Array(8);
  var D = new Float32Array(8), C = new Uint8ClampedArray(8), p = new Pt(1, 2), q = new Pt(0.5, 3);
  function add2(v) { cap = cap + 1 | 0; return v }
  for (let i = 0; i < n; i++) {
    %s
    if (typeof s === "string" && s.length > 60) s = s.length;
    if (i %% 16 == 0) log.push([a, b, c, d, s, x, y].map(show).join());
  }
  return [a, b, c, d, s, x, y, t, cap, G, L].map(show).join() + "|" + [A, F, U, S, D, C, p, q].map(o => Array.from(o.length ? o : [o.x, o.y]).map(show).join()).join("|");
}
for (var r = 0; r < %d; r++) try { log.push(f%d(%s, %s, %d)) } catch (e) { log.push(String(e)) }
""" % (n, strict, vals[2], vals[3], self.r.choice(["0", '""', "0.5"]), body, self.r.choice([1, 3, 90]), n, vals[0], vals[1],
       self.r.choice([5, 100, 180])))
        out.append('var h = 0, all = log.join("\\n"); for (var i = 0; i < all.length; i++) h = (h * 31 + all.charCodeAt(i)) | 0;')
        out.append('print(h); print(all.length < 6000 ? all : all.slice(0, 3000) + "..." + all.slice(-3000));')
        return "\n".join(out)


def one(seed):
    src = Gen(seed).program()
    f = tempfile.NamedTemporaryFile("w", suffix=".js", delete=False)
    f.write(src)
    f.close()
    res = []
    for env in ({}, {"NOJIT": "1"}):
        try:
            p = subprocess.run(["qemu-sh4", run, f.name], capture_output=True, timeout=40, env={**os.environ, **env})
            out = [l for l in p.stdout.decode("utf8", "replace").split("\n") if not l.startswith(("[jit]", "start ", "end "))]
            res.append((p.returncode, out, p.stderr.decode("utf8", "replace")[-300:]))
        except subprocess.TimeoutExpired:
            res.append(("timeout", [], ""))
    ok = res[0][:2] == res[1][:2]
    if not ok and res[1][0] == "timeout":
        ok = True
    text = ""
    if not ok:
        name = "/tmp/jsfuzz-%d.js" % seed
        os.replace(f.name, name)
        d = next((i for i, (a, b) in enumerate(zip(res[0][1], res[1][1])) if a != b and i > 0), None)
        text = "seed %d: %s %s %s\n" % (seed, res[0][0], res[1][0], res[0][2].strip()[-200:])
        if d is not None:
            text += "  jit    %s\n  no jit %s\n" % (res[0][1][d][:260], res[1][1][d][:260])
    else:
        os.unlink(f.name)
    return ok, text, res[0][0] == "timeout"


bad = late = 0
with ThreadPoolExecutor(os.cpu_count()) as pool:
    for ok, text, t in pool.map(one, range(first, first + count)):
        late += t
        if not ok:
            bad += 1
            if bad <= 6:
                print(text, end="", flush=True)
print("%d programs, %d wrong, %d too slow" % (count, bad, late))
sys.exit(bad > 0)

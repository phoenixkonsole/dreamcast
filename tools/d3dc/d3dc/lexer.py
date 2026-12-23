"""Tokenizer for idTech 4 declaration text (.mtr, .def, .skin, .sndshd, ...).

Follows the behaviour of idLexer closely enough for decl parsing:
  * // and /* */ comments
  * "quoted strings" (no escape processing needed for decls)
  * single-character punctuation for { } ( ) , ; = and operators
  * everything else is a word/number token
"""

from __future__ import annotations

# "/", "-", ":" and "." may appear inside path names (LEXFL_ALLOWPATHNAMES),
# so they only act as punctuation at the start of a token.
PUNCT = set("{}(),;=+-*/%<>!&|[]:")
WORD_BREAK = set("{}(),;=+*%<>!&|[]")


class Token(str):
    """A string token that remembers whether it was quoted and its line."""

    quoted: bool
    line: int

    def __new__(cls, text: str, quoted: bool = False, line: int = 0):
        t = super().__new__(cls, text)
        t.quoted = quoted
        t.line = line
        return t


def tokenize(text: str) -> list[Token]:
    out: list[Token] = []
    i, n, line = 0, len(text), 1
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            i += 1
        elif c.isspace():
            i += 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            seg = text[i : (n if j < 0 else j + 2)]
            line += seg.count("\n")
            i = n if j < 0 else j + 2
        elif c == '"':
            j = text.find('"', i + 1)
            if j < 0:
                j = n
            out.append(Token(text[i + 1 : j], True, line))
            line += text.count("\n", i, j)
            i = j + 1
        elif c in PUNCT and not (c in "/:" and i + 1 < n and (text[i + 1].isalnum() or text[i + 1] == "_")):
            # keep negative numbers together: "-0.5"
            if c == "-" and i + 1 < n and (text[i + 1].isdigit() or text[i + 1] == "."):
                j = i + 1
                while j < n and (text[j].isalnum() or text[j] == "."):
                    j += 1
                out.append(Token(text[i:j], False, line))
                i = j
            else:
                out.append(Token(c, False, line))
                i += 1
        else:
            j = i
            while j < n and not text[j].isspace() and text[j] not in WORD_BREAK and text[j] != '"' \
                    and not text.startswith("//", j) and not text.startswith("/*", j):
                j += 1
            out.append(Token(text[i:j], False, line))
            i = j
    return out


class TokenStream:
    def __init__(self, tokens: list[Token]):
        self.t = tokens
        self.i = 0

    def eof(self) -> bool:
        return self.i >= len(self.t)

    def peek(self) -> Token | None:
        return self.t[self.i] if self.i < len(self.t) else None

    def next(self) -> Token:
        if self.i >= len(self.t):
            raise EOFError("unexpected end of decl text")
        tok = self.t[self.i]
        self.i += 1
        return tok

    def expect(self, s: str) -> Token:
        tok = self.next()
        if tok != s:
            raise SyntaxError(f"line {tok.line}: expected '{s}', got '{tok}'")
        return tok

    def skip_braced(self) -> list[Token]:
        """Consume a { ... } block (opening brace not yet consumed)."""
        self.expect("{")
        depth, start = 1, self.i
        while depth:
            tok = self.next()
            if tok == "{" and not tok.quoted:
                depth += 1
            elif tok == "}" and not tok.quoted:
                depth -= 1
        return self.t[start : self.i - 1]

"""GDScript 4 front end for bgodot: tokenizer and parser producing a plain AST.

Blocks are found by the column of their first token, so the same code handles ordinary blocks and
lambda bodies written inside brackets. Expression nodes are N(kind, ...); see the parse_* methods.
"""
import re
import sys


class GDError(Exception):
    pass


class N:
    """AST node: kind plus attributes; `line` is the source line."""
    def __init__(self, kind, line=0, **kw):
        self.kind = kind
        self.line = line
        self.__dict__.update(kw)

    def __repr__(self):
        d = {k: v for k, v in self.__dict__.items() if k not in ("kind", "line")}
        return "%s%r" % (self.kind, d)


class Tok:
    __slots__ = ("t", "v", "line", "col", "sol")

    def __init__(self, t, v, line, col, sol):
        self.t, self.v, self.line, self.col, self.sol = t, v, line, col, sol

    def __repr__(self):
        return "%s:%r@%d" % (self.t, self.v, self.line)


KEYWORDS = {
    "if", "elif", "else", "for", "while", "match", "break", "continue", "pass", "return", "class",
    "class_name", "extends", "is", "in", "as", "self", "signal", "func", "static", "const", "enum",
    "var", "await", "assert", "and", "or", "not", "void", "true", "false", "null", "super", "preload",
}
OPS3 = ["**=", "<<=", ">>=", "..."]
OPS2 = ["->", ":=", "==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=",
        "<<", ">>", "**", ".."]
NUM_RE = re.compile(r"0[xX][0-9a-fA-F_]+|0[bB][01_]+|(?:\d[\d_]*\.?[\d_]*|\.\d[\d_]*)(?:[eE][+-]?\d+)?")
ID_RE = re.compile(r"[A-Za-z_\u0080-￿][A-Za-z0-9_\u0080-￿]*")


def tokenize(src):
    toks = []
    i, n, line, ls = 0, len(src), 1, 0
    depth = 0
    sol = True
    while i < n:
        c = src[i]
        if c == "\n":
            line += 1
            i += 1
            ls = i
            sol = True
            continue
        if c in " \t\r":
            i += 1
            continue
        if c == "\\" and src[i + 1:i + 2] == "\n":     # line continuation
            line += 1
            i += 2
            ls = i
            continue
        if c == "#":
            while i < n and src[i] != "\n":
                i += 1
            continue
        col = 0
        for ch in src[ls:i]:
            col += 4 if ch == "\t" else 1
        start = i
        # strings (with optional r / & / ^ prefix)
        m = re.match(r'[rR&^]?("""|\'\'\'|"|\')', src[i:i + 4])
        if m:
            prefix = m.group(0)[:-len(m.group(1))]
            q = m.group(1)
            raw = prefix.lower() == "r"
            i += len(m.group(0))
            buf = []
            while i < n:
                if src.startswith(q, i):
                    i += len(q)
                    break
                ch = src[i]
                if ch == "\\" and not raw:
                    nx = src[i + 1]
                    buf.append({"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "'": "'", "0": "\0"}.get(nx, nx))
                    i += 2
                    continue
                if ch == "\n":
                    line += 1
                    ls = i + 1
                buf.append(ch)
                i += 1
            kind = "NAME" if prefix == "&" else "PATH" if prefix == "^" else "STR"
            toks.append(Tok(kind, "".join(buf), line, col, sol))
            sol = False
            continue
        m = ID_RE.match(src, i)
        if m:
            w = m.group(0)
            toks.append(Tok("KW" if w in KEYWORDS else "ID", w, line, col, sol))
            i = m.end()
            sol = False
            continue
        if c.isdigit() or (c == "." and src[i + 1:i + 2].isdigit()):
            m = NUM_RE.match(src, i)
            txt = m.group(0)
            if "." in txt and txt.endswith(".") and src[m.end():m.end() + 1] == ".":   # 1..5 is not a float
                txt = txt[:-1]
            clean = txt.replace("_", "")
            if clean[:2].lower() == "0x":
                val = ("INT", int(clean, 16))
            elif clean[:2].lower() == "0b":
                val = ("INT", int(clean, 2))
            elif "." in clean or "e" in clean.lower():
                val = ("FLOAT", float(clean))
            else:
                val = ("INT", int(clean))
            toks.append(Tok(val[0], val[1], line, col, sol))
            i += len(txt)
            sol = False
            continue
        if c in "$%@" :
            # $Path / $"Path" / %Name / @annotation
            if c == "@":
                m = ID_RE.match(src, i + 1)
                toks.append(Tok("ANN", m.group(0), line, col, sol))
                i = m.end()
                sol = False
                continue
            if c == "$":
                j = i + 1
                if src[j:j + 1] in "\"'":
                    q = src[j]
                    k = src.index(q, j + 1)
                    toks.append(Tok("NODEPATH", src[j + 1:k], line, col, sol))
                    i = k + 1
                else:
                    m = re.compile(r"[A-Za-z0-9_/\.%]+").match(src, j)
                    toks.append(Tok("NODEPATH", m.group(0), line, col, sol))
                    i = m.end()
                sol = False
                continue
            if c == "%" and sol is False and toks and toks[-1].t in ("ID", "INT", "FLOAT", "STR", "KW") and not (toks[-1].t == "KW" and toks[-1].v in ("in", "and", "or", "not", "return", "await")) or (c == "%" and toks and toks[-1].v in (")", "]", "}")):
                pass   # modulo operator, handled below
            elif c == "%" and ID_RE.match(src, i + 1):
                m = ID_RE.match(src, i + 1)
                toks.append(Tok("UNIQUE", m.group(0), line, col, sol))
                i = m.end()
                sol = False
                continue
        op = None
        for cand in OPS3:
            if src.startswith(cand, i):
                op = cand
                break
        if not op:
            for cand in OPS2:
                if src.startswith(cand, i):
                    op = cand
                    break
        if not op:
            op = c
        toks.append(Tok("OP", op, line, col, sol))
        i += len(op)
        sol = False
    toks.append(Tok("EOF", None, line + 1, 0, True))
    return toks


ASSIGN_OPS = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", "**="}
BINARY = [   # lowest to highest
    ["or", "||"], ["and", "&&"],
    None,   # not (unary, handled separately)
    ["==", "!=", "<", ">", "<=", ">=", "in", "is", "not in"],
    ["|"], ["^"], ["&"], ["<<", ">>"], ["+", "-"], ["*", "/", "%"],
]


class Parser:
    def __init__(self, src, path="<src>"):
        self.toks = tokenize(src)
        self.p = 0
        self.nest = 0
        self.stmt_start = -1
        self.path = path

    # ---- token access
    def peek(self, k=0):
        t = self.toks[min(self.p + k, len(self.toks) - 1)]
        if self.nest == 0 and t.sol and self.p + k != self.stmt_start and t.t != "EOF":
            return Tok("NL", None, t.line, t.col, True)
        return t

    def raw(self):
        return self.toks[self.p]

    def next(self):
        t = self.peek()
        if t.t == "NL":
            raise self.err("unexpected end of line")
        self.p += 1
        return t

    def err(self, msg):
        t = self.toks[min(self.p, len(self.toks) - 1)]
        return GDError("%s:%d: %s (at %r)" % (self.path, t.line, msg, t.v))

    def is_op(self, v, k=0):
        t = self.peek(k)
        return t.t == "OP" and t.v == v

    def is_kw(self, v, k=0):
        t = self.peek(k)
        return t.t == "KW" and t.v == v

    def accept_op(self, v):
        if self.is_op(v):
            self.p += 1
            return True
        return False

    def accept_kw(self, v):
        if self.is_kw(v):
            self.p += 1
            return True
        return False

    def expect_op(self, v):
        if not self.accept_op(v):
            raise self.err("expected %r" % v)

    def expect_id(self):
        t = self.peek()
        if t.t == "ID" or (t.t == "KW" and t.v in ("void", "signal")):
            self.p += 1
            return t.v
        raise self.err("expected identifier")

    # ---- blocks
    def block(self, parent_col):
        """Statements after ':' : on the same line, or on following lines at one deeper column."""
        t = self.raw()
        line = self.toks[self.p - 1].line
        if t.line == line and t.t != "EOF":
            body = [self.statement(inline=True)]
            while self.accept_op(";"):
                if self.peek().t == "NL":
                    break
                body.append(self.statement(inline=True))
            return body
        col = t.col
        if col <= parent_col:
            raise self.err("expected an indented block")
        body = []
        while True:
            t = self.raw()
            if t.t == "EOF" or not t.sol or t.col != col:
                if t.t != "EOF" and t.sol and t.col > col:
                    raise self.err("unexpected indent")
                break
            if t.t == "OP" and t.v in (")", "]", "}"):
                break
            self.stmt_start = self.p
            body.append(self.statement())
            while self.accept_op(";"):
                if self.peek().t == "NL":
                    break
                body.append(self.statement(inline=True))
        return body

    # ---- module level
    def parse_module(self):
        items = []
        while self.raw().t != "EOF":
            self.stmt_start = self.p
            items.append(self.statement(top=True))
        return N("module", 1, items=items)

    def annotations(self):
        anns = []
        while self.peek().t == "ANN":
            name = self.next().v
            args = []
            if self.is_op("("):
                self.nest += 1
                self.p += 1
                while not self.is_op(")"):
                    args.append(self.expr())
                    if not self.accept_op(","):
                        break
                self.expect_op(")")
                self.nest -= 1
            anns.append((name, args))
            if self.peek().t == "NL" or self.raw().sol and self.raw().t != "ANN":
                self.stmt_start = self.p
        return anns

    def statement(self, top=False, inline=False, col=None):
        t = self.raw()
        line = t.line
        col = t.col if col is None else col
        anns = []
        if t.t == "ANN":
            anns = self.annotations()
            t = self.raw()
            self.stmt_start = self.p
        k = t.v if t.t == "KW" else None
        if k == "static" and self.toks[self.p + 1].v in ("func", "var"):
            self.p += 1
            st = self.statement(top, inline, col)
            st.static = True
            return st
        if k == "extends":
            self.p += 1
            return N("extends", line, base=self.dotted())
        if k == "class_name":
            self.p += 1
            name = self.expect_id()
            if self.accept_kw("extends"):
                pass
            return N("class_name", line, name=name)
        if k == "class":
            self.p += 1
            name = self.expect_id()
            base = None
            if self.accept_kw("extends"):
                base = self.dotted()
            self.expect_op(":")
            return N("class", line, name=name, base=base, body=self.block(col))
        if k == "signal":
            self.p += 1
            name = self.expect_id()
            params = self.params() if self.is_op("(") else []
            return N("signal", line, name=name, params=params)
        if k == "enum":
            return self.enum_decl(line)
        if k in ("var", "const"):
            return self.var_decl(k, line, anns, col)
        if k == "func":
            return self.func_decl(line, col, anns)
        if k == "if":
            return self.if_stmt(line, col)
        if k == "while":
            self.p += 1
            cond = self.expr()
            self.expect_op(":")
            return N("while", line, cond=cond, body=self.block(col))
        if k == "for":
            self.p += 1
            name = self.expect_id()
            vt = None
            if self.accept_op(":"):
                vt = self.type_ref()
            if not self.accept_kw("in"):
                raise self.err("expected 'in'")
            it = self.expr()
            self.expect_op(":")
            return N("for", line, var=name, vtype=vt, iter=it, body=self.block(col))
        if k == "match":
            return self.match_stmt(line, col)
        if k in ("break", "continue", "pass"):
            self.p += 1
            return N(k, line)
        if k == "return":
            self.p += 1
            val = None
            if self.peek().t != "NL" and not self.is_op(";") and self.peek().t != "EOF" and not self.is_op(")"):
                val = self.expr()
            return N("return", line, value=val)
        if k == "assert":
            self.p += 1
            self.expect_op("(")
            self.nest += 1
            cond = self.expr()
            if self.accept_op(","):
                self.expr()
            self.expect_op(")")
            self.nest -= 1
            return N("assert", line, cond=cond)
        # expression or assignment
        e = self.expr()
        t = self.peek()
        if t.t == "OP" and t.v in ASSIGN_OPS:
            self.p += 1
            return N("assign", line, op=t.v, target=e, value=self.expr())
        return N("expr", line, value=e)

    def dotted(self):
        t = self.peek()
        if t.t == "STR":
            self.p += 1
            return t.v
        name = self.expect_id()
        while self.accept_op("."):
            name += "." + self.expect_id()
        return name

    def type_ref(self):
        """Type annotation: Name, A.B, Array[T], Dictionary[K, V], void."""
        t = self.peek()
        if t.t == "KW" and t.v == "void":
            self.p += 1
            return N("type", t.line, name="void", args=[])
        name = self.expect_id()
        while self.is_op(".") and self.peek(1).t == "ID":
            self.p += 1
            name += "." + self.expect_id()
        args = []
        if self.is_op("["):
            self.p += 1
            self.nest += 1
            while not self.is_op("]"):
                args.append(self.type_ref())
                if not self.accept_op(","):
                    break
            self.expect_op("]")
            self.nest -= 1
        return N("type", t.line, name=name, args=args)

    def params(self):
        out = []
        self.expect_op("(")
        self.nest += 1
        while not self.is_op(")"):
            name = self.expect_id()
            ty = default = None
            inferred = False
            if self.accept_op(":="):
                inferred = True
                default = self.expr()
            else:
                if self.accept_op(":"):
                    ty = self.type_ref()
                if self.accept_op("="):
                    default = self.expr()
            out.append(N("param", self.raw().line, name=name, type=ty, default=default, inferred=inferred))
            if not self.accept_op(","):
                break
        self.expect_op(")")
        self.nest -= 1
        return out

    def func_decl(self, line, col, anns):
        self.p += 1
        name = "<lambda>"
        if self.peek().t in ("ID",) or (self.peek().t == "KW" and self.peek().v in ("void", "signal")):
            name = self.expect_id()
        params = self.params()
        ret = None
        if self.accept_op("->"):
            ret = self.type_ref()
        self.expect_op(":")
        return N("func", line, name=name, params=params, ret=ret, body=self.block(col), static=False, anns=anns)

    def var_decl(self, kind, line, anns, col):
        self.p += 1
        name = self.expect_id()
        ty = value = None
        inferred = False
        if self.accept_op(":="):
            inferred = True
            value = self.expr()
        else:
            if self.accept_op(":"):
                if not (self.peek().t == "NL"):
                    ty = self.type_ref()
            if self.accept_op("="):
                value = self.expr()
        n = N("var", line, decl=kind, name=name, type=ty, value=value, inferred=inferred, anns=anns, static=False, getter=None, setter=None)
        if self.is_op(":"):   # property with get/set blocks
            self.p += 1
            body = self.block(col)
            n.accessors = body
        return n

    def enum_decl(self, line):
        self.p += 1
        name = None
        if self.peek().t == "ID":
            name = self.expect_id()
        self.expect_op("{")
        self.nest += 1
        items = []
        while not self.is_op("}"):
            nm = self.expect_id()
            val = None
            if self.accept_op("="):
                val = self.expr()
            items.append((nm, val))
            if not self.accept_op(","):
                break
        self.expect_op("}")
        self.nest -= 1
        return N("enum", line, name=name, items=items)

    def if_stmt(self, line, col):
        self.p += 1
        cond = self.expr()
        self.expect_op(":")
        body = self.block(col)
        orelse = []
        t = self.raw()
        if t.sol and t.col == col and t.t == "KW" and t.v == "elif":
            self.stmt_start = self.p
            orelse = [self.if_stmt(t.line, col)]
        elif t.sol and t.col == col and t.t == "KW" and t.v == "else":
            self.p += 1
            self.expect_op(":")
            orelse = self.block(col)
        return N("if", line, cond=cond, body=body, orelse=orelse)

    def match_stmt(self, line, col):
        self.p += 1
        subject = self.expr()
        self.expect_op(":")
        t = self.raw()
        mcol = t.col
        cases = []
        while True:
            t = self.raw()
            if t.t == "EOF" or not t.sol or t.col != mcol:
                break
            self.stmt_start = self.p
            pats = [self.pattern()]
            while self.accept_op(","):
                pats.append(self.pattern())
            guard = None
            if self.accept_kw("when") if False else False:
                pass
            self.expect_op(":")
            cases.append(N("case", t.line, patterns=pats, body=self.block(mcol)))
        return N("match", line, subject=subject, cases=cases)

    def pattern(self):
        if self.peek().t == "ID" and self.peek().v == "_":
            self.p += 1
            return N("wildcard", self.raw().line)
        if self.is_kw("var"):
            self.p += 1
            return N("bind", self.raw().line, name=self.expect_id())
        return self.expr()

    # ---- expressions
    def expr(self):
        return self.ternary()

    def ternary(self):
        e = self.binary(0)
        if self.is_kw("if") and self.peek().t != "NL":
            line = self.raw().line
            self.p += 1
            cond = self.binary(0)
            if not self.accept_kw("else"):
                raise self.err("expected 'else'")
            other = self.ternary()
            return N("ternary", line, cond=cond, then=e, orelse=other)
        return e

    def binary(self, lvl):
        if lvl == 2:
            return self.not_expr()
        if lvl >= len(BINARY):
            return self.unary()
        left = self.binary(lvl + 1)
        ops = BINARY[lvl]
        while True:
            t = self.peek()
            if t.t == "OP" and t.v in ops:
                op = t.v
                self.p += 1
            elif t.t == "KW" and t.v in ops and t.v in ("or", "and", "in", "is"):
                op = t.v
                self.p += 1
            elif t.t == "KW" and t.v == "not" and "not in" in ops and self.is_kw("in", 1):
                self.p += 2
                op = "not in"
            else:
                break
            if op == "is":
                right = self.type_ref()
                left = N("is", t.line, value=left, type=right)
                continue
            right = self.binary(lvl + 1)
            op = {"||": "or", "&&": "and"}.get(op, op)
            left = N("binop", t.line, op=op, left=left, right=right)
        return left

    def not_expr(self):
        t = self.peek()
        if (t.t == "KW" and t.v == "not") or (t.t == "OP" and t.v == "!"):
            self.p += 1
            return N("not", t.line, value=self.not_expr())
        return self.binary(3)

    def unary(self):
        t = self.peek()
        if t.t == "OP" and t.v in ("-", "+", "~"):
            self.p += 1
            return N("unary", t.line, op=t.v, value=self.unary())
        if t.t == "KW" and t.v == "await":
            self.p += 1
            return N("await", t.line, value=self.unary())
        return self.power()

    def power(self):
        base = self.postfix()
        if self.is_op("**"):
            t = self.next()
            return N("binop", t.line, op="**", left=base, right=self.unary())
        # `as` binds tighter than comparison in practice
        while self.is_kw("as") and self.peek().t != "NL":
            line = self.next().line
            base = N("cast", line, value=base, type=self.type_ref())
        return base

    def args(self):
        out = []
        self.expect_op("(")
        self.nest += 1
        while not self.is_op(")"):
            out.append(self.expr())
            if not self.accept_op(","):
                break
        self.expect_op(")")
        self.nest -= 1
        return out

    def postfix(self):
        e = self.primary()
        while True:
            t = self.peek()
            if t.t != "OP":
                break
            if t.v == ".":
                self.p += 1
                nt = self.next()
                if nt.t not in ("ID", "KW"):
                    raise self.err("expected a member name")
                e = N("attr", t.line, obj=e, name=nt.v)
            elif t.v == "(":
                e = N("call", t.line, fn=e, args=self.args())
            elif t.v == "[":
                self.p += 1
                self.nest += 1
                idx = self.expr()
                self.expect_op("]")
                self.nest -= 1
                e = N("index", t.line, obj=e, index=idx)
            else:
                break
        return e

    def primary(self):
        t = self.next()
        line = t.line
        if t.t in ("INT", "FLOAT"):
            return N("num", line, value=t.v, isfloat=t.t == "FLOAT")
        if t.t == "STR":
            s = t.v
            while self.peek().t == "STR" and False:
                pass
            if self.is_op("%") and False:
                pass
            return N("str", line, value=s)
        if t.t == "NAME":
            return N("strname", line, value=t.v)
        if t.t == "PATH":
            return N("nodepath", line, value=t.v)
        if t.t == "NODEPATH":
            return N("getnode", line, path=t.v)
        if t.t == "UNIQUE":
            return N("getnode", line, path="%" + t.v)
        if t.t == "ID":
            return N("name", line, name=t.v)
        if t.t == "KW":
            v = t.v
            if v in ("true", "false"):
                return N("bool", line, value=v == "true")
            if v == "null":
                return N("null", line)
            if v == "self":
                return N("self", line)
            if v == "super":
                return N("name", line, name="super")
            if v == "preload":
                return N("name", line, name="preload")
            if v == "func":
                self.p -= 1
                return self.lambda_expr()
            if v in ("void", "signal"):
                return N("name", line, name=v)
        if t.t == "OP":
            if t.v == "(":
                self.nest += 1
                e = self.expr()
                self.expect_op(")")
                self.nest -= 1
                return N("paren", line, value=e)
            if t.v == "[":
                self.nest += 1
                items = []
                while not self.is_op("]"):
                    items.append(self.expr())
                    if not self.accept_op(","):
                        break
                self.expect_op("]")
                self.nest -= 1
                return N("array", line, items=items)
            if t.v == "{":
                self.nest += 1
                items = []
                while not self.is_op("}"):
                    k = self.expr()
                    if self.accept_op(":"):
                        v = self.expr()
                    elif self.accept_op("="):   # lua-style {a = 1}
                        if k.kind == "name":
                            k = N("str", k.line, value=k.name)
                        v = self.expr()
                    else:
                        raise self.err("expected ':' in dictionary")
                    items.append((k, v))
                    if not self.accept_op(","):
                        break
                self.expect_op("}")
                self.nest -= 1
                return N("dict", line, items=items)
            if t.v == ".":
                pass
        self.p -= 1
        raise self.err("unexpected token in expression")

    def lambda_expr(self):
        t = self.next()          # 'func'
        col = t.col
        # the statement column that owns the lambda body is the column of the line that holds it
        line_col = col
        for k in range(self.p - 1, -1, -1):
            if self.toks[k].sol:
                line_col = self.toks[k].col
                break
        name = None
        if self.peek().t == "ID":
            name = self.expect_id()
        params = self.params()
        ret = None
        if self.accept_op("->"):
            ret = self.type_ref()
        self.expect_op(":")
        saved = (self.nest, self.stmt_start)
        self.nest = 0
        nxt = self.raw()
        if nxt.line == self.toks[self.p - 1].line:
            self.stmt_start = self.p
            body = [self.statement(inline=True)]
            while self.accept_op(";"):
                body.append(self.statement(inline=True))
        else:
            body = self.block(line_col)
        self.nest, self.stmt_start = saved
        return N("lambda", t.line, name=name, params=params, ret=ret, body=body)


def parse(src, path="<src>"):
    return Parser(src, path).parse_module()


def main(argv):
    ok = bad = 0
    for path in argv:
        try:
            with open(path, encoding="utf-8") as f:
                parse(f.read(), path)
            ok += 1
        except (GDError, IndexError, AttributeError, ValueError) as e:
            bad += 1
            print("FAIL", e if isinstance(e, GDError) else "%s: %r" % (path, e))
    print("parsed %d, failed %d" % (ok, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

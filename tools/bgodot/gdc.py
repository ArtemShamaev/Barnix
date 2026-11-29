"""GDScript compiler of bgodot: AST (gdparse) -> the s-expression text that libgd (rt/gd_interp.c) loads.

Locals are resolved to frame slots here; everything else (members, constants, classes, engine names) is
resolved at run time. See docs/BGODOT.md.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gdparse
from gdparse import N

BINOPS = {"+": 0, "-": 1, "*": 2, "/": 3, "%": 4, "**": 5, "==": 6, "!=": 7, "<": 8, "<=": 9, ">": 10, ">=": 11,
          "&": 12, "|": 13, "^": 14, "<<": 15, ">>": 16, "in": 17, "not in": 18}
COERCE = {"float", "int", "bool", "String", "StringName", "Vector2", "Vector2i", "Vector3", "Vector3i", "Vector4", "Color", "Array",
          "Dictionary", "Rect2", "Basis", "Transform3D", "PackedFloat32Array", "PackedFloat64Array", "PackedInt32Array",
          "PackedInt64Array", "PackedByteArray", "PackedVector3Array", "PackedVector2Array", "PackedColorArray", "PackedStringArray"}


def q(s):
    out = []
    for c in s.encode("utf-8"):
        if c == 0x22:
            out.append('\\"')
        elif c == 0x5c:
            out.append("\\\\")
        elif c == 0x0a:
            out.append("\\n")
        elif c == 0x09:
            out.append("\\t")
        elif c == 0x0d:
            out.append("\\r")
        elif c < 32:
            out.append("\\x%02x" % c)
        else:
            out.append(chr(c))
    return '"' + "".join(out) + '"'


def coerce_name(t):
    if t is None:
        return ""
    return t.name if t.name in COERCE else ("Array" if t.name == "Array" else "")


class Ctx:
    """One function: slot allocation and scopes (lambdas share the enclosing function's slots)."""
    def __init__(self):
        self.scopes = [{}]
        self.next = 0
        self.max = 0

    def push(self):
        self.scopes.append({})

    def pop(self):
        self.scopes.pop()

    def declare(self, name):
        slot = self.next
        self.next += 1
        self.max = max(self.max, self.next)
        self.scopes[-1][name] = slot
        return slot

    def lookup(self, name):
        for sc in reversed(self.scopes):
            if name in sc:
                return sc[name]
        return None


class Compiler:
    def __init__(self, path):
        self.path = path
        self.ctx = None
        self.errors = []

    # ---- expressions
    def expr(self, e):
        k = e.kind
        if k == "num":
            if e.isfloat:
                return "(float %r)" % e.value
            return "(int %d)" % e.value
        if k == "str" or k == "strname":
            return "(str %s)" % q(e.value)
        if k == "nodepath":
            return "(nodepath %s)" % q(e.value)
        if k == "bool":
            return "(true)" if e.value else "(false)"
        if k == "null":
            return "(nil)"
        if k == "self":
            return "(self)"
        if k == "paren":
            return self.expr(e.value)
        if k == "name":
            if e.name == "super":
                return "(self)"
            slot = self.ctx.lookup(e.name) if self.ctx else None
            if slot is not None:
                return "(local %d)" % slot
            return "(name %s)" % q(e.name)
        if k == "getnode":
            return "(getnode %s)" % q(e.path)
        if k == "attr":
            return "(get %s %s)" % (q(e.name), self.expr(e.obj))
        if k == "index":
            return "(index %s %s)" % (self.expr(e.obj), self.expr(e.index))
        if k == "call":
            return self.call(e)
        if k == "binop":
            if e.op == "and":
                return "(and %s %s)" % (self.expr(e.left), self.expr(e.right))
            if e.op == "or":
                return "(or %s %s)" % (self.expr(e.left), self.expr(e.right))
            return "(binop %d %s %s)" % (BINOPS[e.op], self.expr(e.left), self.expr(e.right))
        if k == "not":
            return "(not %s)" % self.expr(e.value)
        if k == "unary":
            if e.op == "-":
                if e.value.kind == "num":
                    v = e.value
                    return ("(float %r)" % -v.value) if v.isfloat else "(int %d)" % -v.value
                return "(neg %s)" % self.expr(e.value)
            if e.op == "~":
                return "(bnot %s)" % self.expr(e.value)
            return self.expr(e.value)
        if k == "ternary":
            return "(ternary %s %s %s)" % (self.expr(e.cond), self.expr(e.then), self.expr(e.orelse))
        if k == "is":
            return "(is %s %s)" % (q(e.type.name.split(".")[-1]), self.expr(e.value))
        if k == "cast":
            return "(as %s %s)" % (q(e.type.name.split(".")[-1]), self.expr(e.value))
        if k == "array":
            return "(array %s)" % " ".join(self.expr(i) for i in e.items)
        if k == "dict":
            return "(dict %s)" % " ".join("%s %s" % (self.expr(a), self.expr(b)) for a, b in e.items)
        if k == "lambda":
            return self.lambda_(e)
        if k == "await":
            return "(await %s)" % self.expr(e.value)
        raise gdparse.GDError("%s:%d: cannot compile expression %s" % (self.path, e.line, k))

    def call(self, e):
        fn = e.fn
        args = " ".join(self.expr(a) for a in e.args)
        if fn.kind == "name":
            if fn.name == "super":
                return "(callsuper %s %s)" % (q(self.cur_func_name), args)
            slot = self.ctx.lookup(fn.name) if self.ctx else None
            if slot is not None:
                return "(callv (local %d) %s)" % (slot, args)
            return "(call %s %s)" % (q(fn.name), args)
        if fn.kind == "attr":
            if fn.obj.kind == "name" and fn.obj.name == "super":
                return "(callsuper %s %s)" % (q(fn.name), args)
            return "(callm %s %s %s)" % (q(fn.name), self.expr(fn.obj), args)
        return "(callv %s %s)" % (self.expr(fn), args)

    def lambda_(self, e):
        ctx = self.ctx
        ctx.push()
        params = []
        for p in e.params:
            slot = ctx.declare(p.name)
            d = self.expr(p.default) if p.default is not None else ""
            params.append("(param %d %s %s)" % (slot, q(coerce_name(p.type)), d))
        body = self.block(e.body)
        ctx.pop()
        return "(lambda (plus %d @NL@) %s %s)" % (len(e.params), " ".join(params), body)

    # ---- statements
    def block(self, stmts):
        self.ctx.push()
        out = [self.stmt(s) for s in stmts]
        self.ctx.pop()
        return "(block %s)" % " ".join(out)

    def target(self, t):
        return self.expr(t)

    def stmt(self, s):
        k = s.kind
        if k == "expr":
            return "(expr %s)" % self.expr(s.value)
        if k == "var":
            init = self.expr(s.value) if s.value is not None else ""
            slot = self.ctx.declare(s.name)   # declared after the initializer is compiled
            ct = coerce_name(s.type)
            if s.inferred and s.value is not None:
                ct = ""
            return "(var %d %s %s)" % (slot, q(ct), init)
        if k == "assign":
            op = -1 if s.op == "=" else BINOPS[s.op[:-1]]
            return "(assign %d %s %s)" % (op, self.target(s.target), self.expr(s.value))
        if k == "if":
            els = ""
            if s.orelse:
                els = " " + self.block(s.orelse)
            return "(if %s %s%s)" % (self.expr(s.cond), self.block(s.body), els)
        if k == "while":
            return "(while %s %s)" % (self.expr(s.cond), self.block(s.body))
        if k == "for":
            it = self.expr(s.iter)
            self.ctx.push()
            slot = self.ctx.declare(s.var)
            body = self.block(s.body)
            self.ctx.pop()
            return "(for %d %s %s)" % (slot, it, body)
        if k == "match":
            cases = []
            for c in s.cases:
                self.ctx.push()
                pats = [self.pattern(p) for p in c.patterns]
                body = self.block(c.body)
                self.ctx.pop()
                cases.append("(case %s %s)" % (" ".join(pats), body))
            return "(match %s %s)" % (self.expr(s.subject), " ".join(cases))
        if k == "return":
            return "(return %s)" % (self.expr(s.value) if s.value is not None else "")
        if k in ("break", "continue", "pass"):
            return "(%s)" % k
        if k == "assert":
            return "(assert %s)" % self.expr(s.cond)
        raise gdparse.GDError("%s:%d: cannot compile statement %s" % (self.path, s.line, k))

    def pattern(self, p):
        if p.kind == "wildcard":
            return "(pat_any)"
        if p.kind == "bind":
            return "(pat_bind %d)" % self.ctx.declare(p.name)
        if p.kind == "array":
            return "(pat_arr %s)" % " ".join(self.pattern(i) for i in p.items)
        return "(pat_expr %s)" % self.expr(p)

    # ---- functions and classes
    def func(self, f, extra_prefix=""):
        self.ctx = Ctx()
        self.cur_func_name = f.name
        params = []
        nreq = 0
        for p in f.params:
            slot = self.ctx.declare(p.name)
        for i, p in enumerate(f.params):
            d = self.expr(p.default) if p.default is not None else ""
            if p.default is None:
                nreq += 1
            ct = coerce_name(p.type)
            if p.inferred:
                ct = ""
            params.append("(param %d %s %s)" % (i, q(ct), d))
        self.ctx.push()
        body_stmts = [self.stmt(s) for s in f.body]
        self.ctx.pop()
        body = "(block %s %s)" % (extra_prefix, " ".join(body_stmts))
        retf = 1 if f.ret is not None and f.ret.name == "float" else 0
        text = "(func %s %d (plus %d %d) (plus %d %d) %s %s)" % (q(f.name), nreq, len(f.params), self.ctx.max, 1 if getattr(f, "static", False) else 0, retf, " ".join(params), body)
        text = text.replace("@NL@", str(self.ctx.max))
        self.ctx = None
        return text

    def member_expr(self, e):
        """An initialiser expression outside a function (no locals)."""
        self.ctx = Ctx()
        self.cur_func_name = "_init"
        t = self.expr(e)
        n = self.ctx.max
        self.ctx = None
        return t.replace("@NL@", str(max(n, 1)))

    def class_body(self, items, name, base):
        out = []
        onready = []
        has_ready = None
        pending_consts = []
        for it in items:
            if it.kind == "var":
                bits = (1 if it.decl == "const" else 0) | (2 if (getattr(it, "static", False) or it.decl == "const") else 0)
                anns = [a[0] for a in (it.anns or [])]
                ct = coerce_name(it.type)
                if it.inferred:
                    ct = ""
                if "onready" in anns:
                    if it.value is not None:
                        onready.append((it.name, it.value))
                    out.append("(var %s %d (plus %s))" % (q(it.name), bits, q(ct)))
                    continue
                init = self.member_expr(it.value) if it.value is not None else ""
                out.append("(var %s %d (plus %s) %s)" % (q(it.name), bits, q(ct), init))
            elif it.kind == "func":
                if it.name == "_ready":
                    has_ready = it
                    continue
                out.append(self.func(it))
            elif it.kind == "signal":
                out.append("(signal %s)" % q(it.name))
            elif it.kind == "enum":
                nxt = None
                prev = None
                names = []
                for i, (nm, val) in enumerate(it.items):
                    if val is not None:
                        init = self.member_expr(val)
                    elif prev is None:
                        init = "(int 0)"
                    else:
                        init = "(binop 0 (name %s) (int 1))" % q(prev)
                    out.append("(var %s 3 (plus \"\") %s)" % (q(nm), init))
                    prev = nm
                    names.append(nm)
                if it.name:
                    out.append("(var %s 3 (plus \"\") (dict %s))" % (q(it.name), " ".join("(str %s) (name %s)" % (q(n), q(n)) for n in names)))
            elif it.kind == "class":
                out.append(self.inner_class(it))
            elif it.kind in ("extends", "class_name"):
                continue
            else:
                raise gdparse.GDError("%s:%d: unsupported member %s" % (self.path, it.line, it.kind))
        if onready or has_ready:
            f = has_ready or N("func", 0, name="_ready", params=[], ret=None, body=[], static=False, anns=[])
            prefix = []
            self.ctx = Ctx()
            self.cur_func_name = "_ready"
            for nm, val in onready:
                prefix.append("(assign -1 (name %s) %s)" % (q(nm), self.expr(val)))
            self.ctx = None
            out.append(self.func(f, " ".join(prefix)))
        return out

    def inner_class(self, c):
        body = self.class_body(c.body, c.name, c.base)
        return "(class %s %s\n%s)" % (q(c.name), q(c.base or "RefCounted"), "\n".join(body))


def compile_script(src, path):
    mod = gdparse.parse(src, path)
    comp = Compiler(path)
    base = "RefCounted"
    cname = None
    for it in mod.items:
        if it.kind == "extends":
            base = it.base
        elif it.kind == "class_name":
            cname = it.name
    if cname is None:
        cname = "_" + os.path.splitext(os.path.basename(path))[0]
    body = comp.class_body(mod.items, cname, base)
    return "(class %s %s\n%s)\n" % (q(cname), q(base), "\n".join(body))


# ---------------------------------------------------------------- scenes
def convert_value(text):
    """A text-resource value as an expression, or None when it needs a resource."""
    t = text.strip()
    if re.fullmatch(r"-?\d+", t):
        return "(int %s)" % t
    if re.fullmatch(r"-?\d*\.?\d+(e[+-]?\d+)?", t, re.I):
        return "(float %s)" % t
    if t in ("true", "false"):
        return "(%s)" % t
    if t == "null":
        return "(nil)"
    if t.startswith('"') and t.endswith('"'):
        return "(str %s)" % q(t[1:-1].replace('\\"', '"'))
    m = re.fullmatch(r"(Vector2|Vector3|Vector2i|Vector3i|Color|Vector4|Rect2)\((.*)\)", t)
    if m:
        args = [a.strip() for a in m.group(2).split(",")]
        conv = []
        for a in args:
            c = convert_value(a)
            if c is None:
                return None
            conv.append(c)
        return "(call %s %s)" % (q(m.group(1)), " ".join(conv))
    m = re.fullmatch(r"NodePath\(\"(.*)\"\)", t)
    if m:
        return "(nodepath %s)" % q(m.group(1))
    return None


def compile_scene(text, path):
    ext = {}
    for m in re.finditer(r'\[ext_resource ([^\]]*)\]', text):
        a = dict(re.findall(r'(\w+)="([^"]*)"', m.group(1)))
        ext[a.get("id")] = a
    nodes = []
    cur = None
    for line in text.split("\n"):
        line = line.rstrip()
        m = re.match(r"\[node ([^\]]*)\]", line)
        if m:
            a = dict(re.findall(r'(\w+)="([^"]*)"', m.group(1)))
            cur = {"name": a.get("name", "Node"), "type": a.get("type", "Node"), "parent": a.get("parent"), "script": "", "props": []}
            nodes.append(cur)
            continue
        if line.startswith("["):
            cur = None
            continue
        if cur is not None and " = " in line:
            k, v = line.split(" = ", 1)
            m2 = re.fullmatch(r'ExtResource\("([^"]*)"\)', v.strip())
            if k == "script" and m2 and m2.group(1) in ext:
                cur["script"] = ext[m2.group(1)]["path"]
            else:
                c = convert_value(v)
                if c is not None:
                    cur["props"].append((k, c))
    # parent paths -> indexes
    paths = {}
    out = []
    for i, n in enumerate(nodes):
        if n["parent"] is None:
            pidx = -1
            paths["."] = i
            full = ""
        else:
            pidx = paths.get(n["parent"], 0)
            full = n["name"] if n["parent"] == "." else n["parent"] + "/" + n["name"]
        paths[full or "."] = i
        props = " ".join("(set %s %s)" % (q(k), v) for k, v in n["props"])
        out.append("(node %s %s (plus %d) (str %s) %s)" % (q(n["name"]), q(n["type"]), pidx, q(n["script"]), props))
    return "(scene\n%s)\n" % "\n".join(out)


if __name__ == "__main__":
    for p in sys.argv[1:]:
        sys.stdout.write(compile_script(open(p, encoding="utf-8").read(), p))

#!/usr/bin/env python3
"""Transpile the 2026 PlayPlay response-mixing Kotlin (echo/Natune lineage)
into C++ for cspot.

    transpile.py <Leaves.kt> <Pipeline.kt> <outdir>

Emits playplay_leaves.h/.cpp and playplay_pipeline.h/.cpp next to a hand
written playplay_key.h (the entry point). The Kotlin copies live in kotlin/
so this can be re-run when Spotify rotates the routine again.

Semantics kept from Kotlin:
  * every value is int64_t (Kotlin Long), shifts stay arithmetic except
    ushr;
  * every infix operation gets explicit parentheses, because C++ shift/and/
    xor/or precedence differs from Kotlin's single-level infix rule;
  * table[] -> kTable[], leaves.evaluate -> Evaluate, java.lang rotations
    -> PP_Rotl64/PP_Rotr64/PP_Rotl32/PP_Rotr32.
"""
import re
import sys

WORD_OPS = {"and", "or", "xor", "shl", "shr", "ushr"}

TOKEN_RE = re.compile(r"""
    \s+
  | "[^"]*"
  | 0[xX][0-9a-fA-F_]+[uUlL]*
  | \d[\d_]*[uUlL]*
  | [A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*
  | <<|>>|<=|>=|==|!=|&&|\|\||\?:
  | .
""", re.VERBOSE)


def lex(src):
    toks, pos = [], 0
    while pos < len(src):
        m = TOKEN_RE.match(src, pos)
        if not m:
            raise SyntaxError(f"lex error at {src[pos:pos+50]!r}")
        text, pos = m.group(0), m.end()
        if text.isspace():
            continue
        toks.append(text)
    return toks


class Parser:
    def __init__(self, toks):
        self.toks, self.i = toks, 0

    def peek(self, k=0):
        j = self.i + k
        return self.toks[j] if j < len(self.toks) else None

    def next(self):
        t = self.toks[self.i]
        self.i += 1
        return t

    def expect(self, val):
        t = self.next()
        if t != val:
            raise SyntaxError(f"expected {val!r} near {t!r}")
        return t

    def parse(self):
        e = self.expr()
        return e

    # Kotlin precedence (loosest first): || && ==/!= then the infix
    # functions (and/or/xor/shl/shr/ushr), then + -, then * /.
    def expr(self):
        left = self.and_()
        while self.peek() == "||":
            self.next()
            left = ("cmp", "||", left, self.and_())
        return left

    def and_(self):
        left = self.equality()
        while self.peek() == "&&":
            self.next()
            left = ("cmp", "&&", left, self.equality())
        return left

    def equality(self):
        left = self.comparison()
        while self.peek() in ("==", "!="):
            op = self.next()
            left = ("cmp", op, left, self.comparison())
        return left

    def comparison(self):
        left = self.infix()
        while self.peek() in ("<", ">", "<=", ">="):
            op = self.next()
            left = ("cmp", op, left, self.infix())
        return left

    # the infix functions share one precedence level, left associative
    def infix(self):
        left = self.add()
        while self.peek() in WORD_OPS:
            op = self.next()
            left = ("inf", op, left, self.add())
        return left

    def add(self):
        left = self.mul()
        while self.peek() in ("+", "-"):
            op = self.next()
            left = ("bin", op, left, self.mul())
        return left

    def mul(self):
        left = self.unary()
        while self.peek() in ("*", "/", "%"):
            op = self.next()
            left = ("bin", op, left, self.unary())
        return left

    def unary(self):
        if self.peek() == "-":
            self.next()
            return ("un", "-", self.unary())
        return self.postfix()

    def postfix(self):
        node = self.primary()
        while True:
            t = self.peek()
            if t == ".":
                self.next()
                name = self.next()
                if self.peek() == "(":
                    self.next()
                    args = self.args()
                    node = ("method", name, args, node)
                else:
                    node = ("prop", name, node)
            elif t == "[":
                self.next()
                idx = self.expr()
                self.expect("]")
                node = ("index", node, idx)
            elif t == "{":
                # lambda arg of a call like getOrElse(0) { 0L }: already
                # consumed by args(); a bare { here means trailing lambda
                self.next()
                body = self.expr()
                self.expect("}")
                node = ("lambda", node, body)
            else:
                break
        return node

    def primary(self):
        t = self.peek()
        if t == "(":
            self.next()
            e = self.expr()
            self.expect(")")
            return e
        if t == "if":
            self.next()
            cond = self.expr()
            then = self.expr()
            self.expect("else")
            else_ = self.expr()
            return ("iff", cond, then, else_)
        if t is not None and t.startswith('"'):
            self.next()
            return ("str", t)
        if t is not None and re.match(r"^(0[xX][0-9a-fA-F_]+|\d[\d_]*)[uUlL]*$", t):
            self.next()
            return ("num", t)
        if t is not None and re.match(r"^[A-Za-z_]", t):
            self.next()
            if self.peek() == "(":
                self.next()
                args = self.args()
                return ("call", t, args)
            return ("id", t)
        raise SyntaxError(f"unexpected token {t!r}")

    def args(self):
        args = []
        if self.peek() == ")":
            self.next()
            return args
        while True:
            args.append(self.expr())
            if self.peek() == ",":
                self.next()
                continue
            self.expect(")")
            break
        return args


def num_out(t):
    s = t
    uns = "U" in s or "u" in s
    s = re.sub(r"[uUlL]+$", "", s)
    if uns:
        return "(int64_t)" + s + "ULL"
    if s.lower().startswith("0x"):
        return s + "LL"
    return s + "LL"


class Emit:
    def __init__(self, leaves=False):
        self.leaves = leaves

    def go(self, node):
        kind = node[0]
        if kind == "str":
            return node[1]
        if kind == "num":
            return num_out(node[1])
        if kind == "id":
            n = node[1]
            if self.leaves:
                if n == "table":
                    return "kTable"
                if n in ("leaf0", "leaf1"):
                    return "*out" + n[4]
            return n
        if kind == "call":
            return self.call(node[1], node[2])
        if kind == "method":
            name, args, recv = node[1], node[2], node[3]
            r = self.go(recv)
            if name == "toInt":
                return f"(int32_t)({r})"
            if name == "toLong":
                return f"(int64_t)({r})"
            if name == "toByte":
                return f"(int8_t)({r})"
            if name == "toUInt":
                return f"(uint32_t)({r})"
            if name == "toDouble":
                return f"(double)({r})"
            if name == "toString":
                return f"std::to_string({r})"
            if name == "size":
                return f"(int64_t)({r}).size()"
            raise SyntaxError(f"method {name}")
        if kind == "prop":
            return f"{self.go(node[2])}.{node[1]}"
        if kind == "index":
            return f"{self.go(node[1])}[{self.go(node[2])}]"
        if kind == "un":
            return f"(-{self.go(node[2])})"
        if kind == "bin":
            return f"({self.go(node[2])} {node[1]} {self.go(node[3])})"
        if kind == "inf":
            op = node[1]
            l, r = self.go(node[2]), self.go(node[3])
            if op == "and":
                return f"({l} & {r})"
            if op == "or":
                return f"({l} | {r})"
            if op == "xor":
                return f"({l} ^ {r})"
            if op == "shl":
                return f"({l} << {r})"
            if op == "shr":
                return f"({l} >> {r})"
            if op == "ushr":
                return f"(int64_t)((uint64_t)({l}) >> {r})"
        if kind == "cmp":
            return f"({self.go(node[2])} {node[1]} {self.go(node[3])})"
        if kind == "iff":
            return f"(({self.go(node[1])}) ? {self.go(node[2])} : {self.go(node[3])})"
        if kind == "lambda":
            # e.g. args.getOrElse(0) { 0L } -> Arg handled in call(); fallback
            return self.go(node[2])
        raise SyntaxError(f"emit {kind}")

    def call(self, name, args):
        a = [self.go(x) for x in args]
        if name == "java.lang.Long.rotateLeft":
            return f"PP_Rotl64({a[0]}, (int){a[1]})"
        if name == "java.lang.Long.rotateRight":
            return f"PP_Rotr64({a[0]}, (int){a[1]})"
        if name == "java.lang.Integer.rotateLeft":
            return f"PP_Rotl32({a[0]}, (int){a[1]})"
        if name == "java.lang.Integer.rotateRight":
            return f"PP_Rotr32({a[0]}, (int){a[1]})"
        if name == "error":
            return f"throw std::runtime_error({a[0]})"
        if name == "require":
            return f"((void)({a[0]}), 0)"
        if name == "longArrayOf":
            return "std::vector<int64_t>{" + ", ".join(a) + "}"
        if name == "hashMapOf":
            return "LMap()"
        if name == "hex":
            return a[0]  # not reached; handled as method
        if name.startswith("leaves."):
            inner = name.split(".", 1)[1]
            if inner == "evaluate":
                return f"LeavesEvaluate({', '.join(a)})"
            if inner == "lookup":
                return f"kTable[{a[0]}]"
        if name == "call":
            # call("name", expr, ...) -> Call("name", {expr, ...})
            return f"Call({a[0]}, {{{', '.join(a[1:])}}})"
        if name in ("s",):
            return f"S({', '.join(a)});"
        if name == "r":
            return f"R({', '.join(a)})"
        if name == "g":
            return f"G({', '.join(a)})"
        return f"{name}({', '.join(a)})"


def parse_expr(src, leaves=False):
    p = Parser(lex(src))
    e = p.parse()
    if p.peek() is not None:
        raise SyntaxError(f"trailing tokens after expr: {p.peek()!r}")
    return Emit(leaves).go(e)


def stmt_one_line(src, leaves=False):
    """A lone statement (the tail of a single-line if): convert, add ;."""
    src = src.strip()
    p = Parser(lex(src))
    try:
        node = p.parse()
        if p.peek() is None:
            return Emit(leaves).go(node) + ";"
    except SyntaxError:
        pass
    return stmt(src, leaves)


# ------------------------------------------------------------ statements

def stmt(src, leaves=False):
    """One Kotlin statement -> one (or more) C++ lines."""
    st = src.strip()
    if not st:
        return ""
    ind = len(src) - len(src.lstrip())
    pad = " " * ind

    # var/val declarations
    m = re.match(r"^(?:var|val) (\w+)(?::\s*[\w<>, ]+)?\s*=\s*(.+)$", st)
    if m:
        name, expr = m.group(1), m.group(2).strip()
        if expr == "0L":
            return f"{pad}int64_t {name} = 0;"
        if expr == "hashMapOf<String,Long>()":
            return f"{pad}LMap {name};"
        if expr == "PlayPlayLeaves()":
            return f"{pad}PlayPlayLeaves {name};"
        if expr.startswith("longArrayOf("):
            return f"{pad}std::vector<int64_t> {name} = {parse_expr(expr, leaves)};"
        if expr.startswith("ByteArray("):
            m2 = re.match(r"ByteArray\((\d+)\)\s*\{(\w+)\s*->\s*(.+)\}$", expr)
            if m2:
                size, iv, body = m2.groups()
                return (f"{pad}std::vector<uint8_t> {name}({size});\n"
                        f"{pad}for (int64_t {iv} = 0; {iv} < {size}LL; {iv}++) {{\n"
                        f"{pad}  {name}[{iv}] = (uint8_t)({parse_expr(body, leaves)});\n"
                        f"{pad}}}")
            return f"{pad}int64_t {name} = {parse_expr(expr, leaves)};"
        return f"{pad}int64_t {name} = {parse_expr(expr, leaves)};"
    m = re.match(r"^(?:var|val) (\w+)(?::\s*[\w<>, ]+)?$", st)
    if m:
        return f"{pad}int64_t {m.group(1)} = 0;"

    # map element writes
    m = re.match(r'^(e|g)\["([^"]+)"\]\s*=\s*(.+)$', st)
    if m:
        which, key, expr = m.groups()
        if which == "g":
            return f'{pad}globals_["{key}"] = {parse_expr(expr, leaves)};'
        m2 = re.match(r'args\.getOrElse\((\d+)\)\s*\{\s*0L\s*\}$', expr)
        if m2:
            return f'{pad}e["{key}"] = Arg(args, {m2.group(1)});'
        return f'{pad}e["{key}"] = {parse_expr(expr, leaves)};'

    # s(e,"name", expr) / plain assignment
    m = re.match(r"^s\((e),\"([^\"]+)\",\s*(.+)\)$", st)
    if m:
        return f'{pad}S(e, "{m.group(2)}", {parse_expr(m.group(3), leaves)});'

    # call("name", args...) -> Call("name", {args...});
    m = re.match(r"^call\((.*)\)$", st)
    if m:
        return f"{pad}{parse_expr(st, leaves)};"
    m = re.match(r"^chain\(\*args\)$", st)
    if m:
        return f"{pad}Chain(args);"

    m = re.match(r"^(\w+)\s*=\s*(.+)$", st)
    if m:
        target, expr = m.groups()
        if leaves and target in ("leaf0", "leaf1"):
            return f"{pad}*out{target[4]} = {parse_expr(expr, leaves)};"
        return f"{pad}{target} = {parse_expr(expr, leaves)};"

    # control flow that only needs inner-expression conversion
    m = re.match(r"^while\s*\((.*)\)\s*\{$", st)
    if m:
        return f"{pad}while ({parse_expr(m.group(1), leaves)}) {{"
    m = re.match(r"^if\s*\((.*)\)\s*\{$", st)
    if m:
        return f"{pad}if ({parse_expr(m.group(1), leaves)}) {{"
    m = re.match(r"^if\s*\((.*)\)\s+(\S.*)$", st)
    if m:
        # single-line if: condition, then a statement
        cond, tail = m.group(1), m.group(2).strip()
        inner = stmt_one_line(tail, leaves)
        return (f"{pad}if ({parse_expr(cond, leaves)}) {{\n"
                f"{pad}    {inner}\n"
                f"{pad}}}")
    m = re.match(r"^\}\s*else\s*\{$", st)
    if m:
        return f"{pad}}} else {{"
    m = re.match(r"^else\s+if\s*\((.*)\)\s*\{$", st)
    if m:
        return f"{pad}}} else if ({parse_expr(m.group(1), leaves)}) {{"
    m = re.match(r"^for\s*\((\w+)\s+in\s+0 until (\w+)\)\s*\{$", st)
    if m:
        return f"{pad}for (int64_t {m.group(1)} = 0; {m.group(1)} < {m.group(2)}; {m.group(1)}++) {{"
    m = re.match(r"^for\s*\((\w+)\s+in\s+(\d+) until (\d+)\)\s*\{$", st)
    if m:
        return f"{pad}for (int64_t {m.group(1)} = {m.group(2)}LL; {m.group(1)} < {m.group(3)}LL; {m.group(1)}++) {{"
    m = re.match(r"^return (.+)$", st)
    if m:
        expr = m.group(1)
        m2 = re.match(r"^(\w+) to (\w+)$", expr)
        if m2:
            return f"{pad}return std::make_pair({m2.group(1)}, {m2.group(2)});"
        return f"{pad}return {parse_expr(expr, leaves)};"
    if st == "return":
        return f"{pad}return;"
    m = re.match(r"^(\w+)\.clear\(\)$", st)
    if m:
        target = m.group(1)
        return f"{pad}{'globals_' if target == 'g' else target}.clear();"
    m = re.match(r"^g\.clear\(\)$", st)
    if m:
        return f"{pad}globals_.clear();"
    m = re.match(r"^error\((.+)\)$", st)
    if m:
        return f"{pad}throw std::runtime_error({m.group(1)});"
    m = re.match(r"^require\((.+)\)$", st)
    if m:
        return ""
    if st in ("}", "else -> error(\"x\")"):
        return pad + st
    if st == "break":
        return f"{pad}break;"
    if st == "continue":
        return f"{pad}continue;"
    # val x = wrapperPair(...) returns a pair, not an int64_t
    m = re.match(r"^val (\w+) = wrapperPair\((.*)\)$", st)
    if m:
        return f"{pad}auto {m.group(1)} = wrapperPair({parse_expr(m.group(2), leaves)});"
    # generic expression statement (bare calls, leftover if-expressions)
    if st and not st.startswith("//"):
        try:
            return f"{pad}{parse_expr(st, leaves)};"
        except SyntaxError:
            pass
    # fallback: pass through (function headers, case labels, comments)
    return pad + st


def transpile_body(body_lines, leaves=False):
    out = []
    for line in body_lines:
        r = stmt(line, leaves)
        out.extend(r.split("\n") if r else [])
    return out
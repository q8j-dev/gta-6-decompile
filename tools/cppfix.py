import os
import re
import sys
import subprocess

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "fdc"))
import pipeline

ROOT = pipeline.ROOT
LINE_RE = re.compile(r"^(?P<file>(?:[A-Za-z]:)?[^:\n]+):(?P<line>\d+):(?P<col>\d+):(?P<ranges>(?:\{\d+:\d+-\d+:\d+\})*):? (?P<kind>error|note): (?P<msg>.*)$", re.M)
FIELD_TYPES = {"8": "uint8_t", "16": "uint16_u", "32": "uint32_u", "64": "uint64_u", "128": "uint128_u", "f32": "float_u", "f64": "double_u"}
REGS_CALL = "((__regs_t (*)(FD_ANYARGS))"
RANGE_RE = re.compile(r"\{(\d+):(\d+)-(\d+):(\d+)\}")
WRAP = [
    re.compile(r"cannot initialize (?:a variable|return object|a parameter) of type '([^']+)'"),
    re.compile(r"^assigning to '([^']+)'(?: \(aka '[^']+'\))? from incompatible type"),
    re.compile(r"incompatible pointer types (?:assigning to|initializing|returning '[^']+'(?: \(aka '[^']+'\))? from a function with result type|passing '[^']+'(?: \(aka '[^']+'\))? to parameter of type) '([^']+)'"),
    re.compile(r"incompatible (?:integer to pointer|pointer to integer) conversion (?:assigning to|initializing|returning '[^']+'(?: \(aka '[^']+'\))? from a function with result type|passing '[^']+'(?: \(aka '[^']+'\))? to parameter of type) '([^']+)'"),
]
ARG_RE = re.compile(r"no known conversion from '[^']+'(?: \(aka '[^']+'\))? to '([^']+)'(?: \(aka '[^']+'\))? for (\d+)(?:st|nd|rd|th) argument|cannot convert argument of incomplete type '[^']+'(?: \(aka '[^']+'\))? to '([^']+)'(?: \(aka '[^']+'\))? for (\d+)(?:st|nd|rd|th) argument")


DIAG = ["-fsyntax-only", "-ferror-limit=0", "-fno-caret-diagnostics", "-fdiagnostics-print-source-range-info"]


def flags(cpp=True):
    if not cpp:
        return [f for f in pipeline.BASE_FLAGS if f != "-c"] + DIAG + pipeline.DEFAULT_OPT
    return [f for f in pipeline.BASE_FLAGS if not f.startswith("-std=") and "implicit" not in f and f != "-c"] + \
        ["-std=gnu++17", "-x", "c++"] + DIAG + pipeline.DEFAULT_OPT


def split_args(text, start):
    depth = 0
    i = start
    out = []
    cur = start
    while i < len(text):
        c = text[i]
        if c in "\"'":
            q = c
            i += 1
            while i < len(text) and text[i] != q:
                i += 2 if text[i] == "\\" else 1
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                out.append((cur, i))
                return out
            depth -= 1
        elif c == "," and depth == 0:
            out.append((cur, i))
            cur = i + 1
        i += 1
    return None


_LANG = {"cpp": True}


VEC_CONVERT = {"v128_t": "as_v128", "float": "low_f32", "double": "low_f64"}


def wrap(text, a, b, to, got=""):
    conv = VEC_CONVERT.get(to.strip())
    if conv and "*" not in got and (conv == "as_v128" or "v128" in got or text.startswith("as_v128(", a)):
        if not text.startswith(conv + "(", a):
            return (a, b, conv + "(", ")")
    if text.startswith(f"(({to})(", a) and _LANG["cpp"]:
        return (a, b, "FD_ANY(", ")")
    return (a, b, f"(({to})(", "))")


CAST_TAIL_RE = re.compile(r"\((?:const )?(?:struct |unsigned )?\w+(?: \w+)? ?\**\) ?$")


def operand_start(text, e):
    if e < 0:
        return None
    if text[e].isalnum() or text[e] == "_":
        while e >= 0 and (text[e].isalnum() or text[e] == "_"):
            e -= 1
        a = e + 1
    elif text[e] in ")]":
        close, open_ = text[e], "(" if text[e] == ")" else "["
        depth = 0
        a = None
        while e >= 0:
            if text[e] == close:
                depth += 1
            elif text[e] == open_:
                depth -= 1
                if depth == 0:
                    a = e
                    break
            e -= 1
        if a is None:
            return None
        if a > 0 and (text[a - 1].isalnum() or text[a - 1] == "_" or text[a - 1] in ")]"):
            inner = operand_start(text, a - 1)
            if inner is not None and not CAST_TAIL_RE.search(text, max(0, a - 120), a):
                a = inner
    else:
        return None
    if text[a - 2: a] == "->":
        obj = operand_start(text, a - 3)
        if obj is not None:
            return obj
    elif a > 0 and text[a - 1] == ".":
        obj = operand_start(text, a - 2)
        if obj is not None:
            return obj
    return a


def left_operand(text, at):
    if at >= len(text) or text[at] not in "+-[":
        return None
    e = at - 1
    while e >= 0 and text[e] == " ":
        e -= 1
    a = operand_start(text, e)
    if a is None:
        return None
    b = e + 1
    while True:
        m = CAST_TAIL_RE.search(text, max(0, a - 120), a)
        if m:
            a = m.start()
            continue
        if a > 0 and text[a - 1] in "&*":
            p = a - 2
            while p >= 0 and text[p] == " ":
                p -= 1
            if p < 0 or text[p] in "(,=!?:" or CAST_TAIL_RE.search(text, max(0, a - 121), a - 1):
                a -= 1
                continue
        return a, b


def matching(text, a):
    depth = 0
    for i in range(a, len(text)):
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return i
    return None


def callee_in(text, a, b, members=False):
    for m in re.finditer(r"([A-Za-z_]\w*)\s*\(", text[a:b]):
        name = m.group(1)
        if name in ("sizeof", "__typeof__", "FD_ANY") or text[a + m.end() - 1: a + m.end() + 2] == "(*)":
            continue
        if text[a + m.start() - 1: a + m.start()] in (">", "."):
            if members:
                return None
            continue
        return a + m.start(), a + m.start() + len(name)
    return None


def offsets(lines):
    out = [0]
    for line in lines:
        out.append(out[-1] + len(line) + 1)
    return out


DOUBLE_CAST_RE = re.compile(r"\(\(\(([\w ]+?) \(\*\)\(FD_ANYARGS\)\)([\w ]+?)\) \(\*\)\(FD_ANYARGS\)\)")


def undouble(text):
    return DOUBLE_CAST_RE.sub(lambda m: f"({m.group(1)} (*)(FD_ANYARGS))", text)


CAST_RE = re.compile(r"\(\(([\w ]+?\**) \(\*\)\(FD_ANYARGS\)\)")


def retype(text, a, b, to):
    m = CAST_RE.search(text, a, b)
    arrow = text.find("->", a, b)
    if m and (arrow < 0 or m.start() < arrow):
        return (m.start(1), m.end(1), to)
    return None


def repair(path, src_root, rounds=40, cpp=True):
    with open(path) as f:
        text = f.read()
    fixed = undouble(text)
    if fixed != text:
        text = fixed
        with open(path, "w") as f:
            f.write(text)
    inc = ["-I", os.path.join(src_root, "include"), "-I", src_root]
    _LANG["cpp"] = cpp
    for rnd in range(rounds):
        p = subprocess.run([pipeline.CLANG] + flags(cpp) + inc + [path], capture_output=True, text=True)
        if p.returncode == 0:
            return True, rnd
        lines = text.split("\n")
        offs = offsets(lines)
        edits = []
        repl = []
        undeclared = set()
        diags = list(LINE_RE.finditer(p.stderr))
        for k, d in enumerate(diags):
            if d.group("kind") != "error":
                continue
            if not (os.path.exists(d.group("file")) and os.path.samefile(d.group("file"), path)):
                continue
            msg = d.group("msg")
            ranges = [tuple(int(x) for x in r) for r in RANGE_RE.findall(d.group("ranges"))]
            m = re.match(r"no member named '(f0x([0-9a-f]+)_(8|16|32|64|128|f32|f64))' in ", msg)
            if m:
                at = offs[int(d.group("line")) - 1] + int(d.group("col")) - 1
                if text.startswith(m.group(1), at):
                    arrow = text[at - 2: at] == "->"
                    dot = not arrow and text[at - 1: at] == "."
                    base = operand_start(text, at - (3 if arrow else 2)) if arrow or dot else None
                    if base is not None:
                        obj = text[base: at - (2 if arrow else 1)]
                        ptr = f"({obj})" if arrow else f"&({obj})"
                        repl.append((base, at + len(m.group(1)), f"(*({FIELD_TYPES[m.group(3)]} *)((char *){ptr} + 0x{m.group(2)}))"))
                continue
            if "'__regs_t'" in msg and ranges and not msg.startswith("no viable conversion from returned"):
                l1, c1, l2, c2 = ranges[-1] if msg.startswith("assigning") else ranges[0]
                a, b = offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1
                at = text.find(REGS_CALL, a, b)
                if at >= 0:
                    callee_end = matching(text, at)
                elif "__tailcall" not in text[a:b]:
                    callee = callee_in(text, a, b)
                    at, callee_end = (callee[0], callee[1] - 1) if callee else (-1, None)
                if at >= 0 and callee_end is not None and text[callee_end + 1: callee_end + 2] == "(":
                    close = matching(text, callee_end + 1)
                    if close is not None:
                        edits.append((at, close + 1, "((uint64_t)(", ").reg[0])"))
                        continue
            m = re.match(r"returning 'void' from a function with incompatible result type '([^']+)'", msg)
            if m and ranges:
                l1, c1, l2, c2 = ranges[0]
                r = retype(text, offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1, m.group(1))
                if r:
                    repl.append(r)
                continue
            if msg.startswith("operand of type 'void' where") and ranges:
                l1, c1, l2, c2 = ranges[0]
                a, b = offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1
                at = text.find("((void (*)(FD_ANYARGS))", a, b)
                if at >= 0:
                    repl.append((at, at + len("((void (*)(FD_ANYARGS))"), "((uint64_t (*)(FD_ANYARGS))"))
                continue
            m = re.match(r"invalid operands to binary expression \('(float|double)' and 'uint128_t'|invalid operands to binary expression \('uint128_t'(?: \(aka '[^']+'\))? and '(float|double)'", msg)
            if m and len(ranges) == 2:
                l1, c1, l2, c2 = ranges[0 if m.group(1) else 1]
                edits.append((offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1, "as_u128(", ")"))
                continue
            to = None
            for w in WRAP:
                m = w.search(msg)
                if m:
                    to = m.group(1)
                    break
            if to and ranges:
                l1, c1, l2, c2 = ranges[-1]
                a, b = offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1
                caret = offs[int(d.group("line")) - 1] + int(d.group("col")) - 1
                if "__tailcall" in text[a:b] and a < caret < b:
                    e = caret
                    depth = 0
                    while e < b:
                        ch = text[e]
                        if ch in "([":
                            depth += 1
                        elif ch in ")]":
                            if depth == 0:
                                break
                            depth -= 1
                        elif ch == "," and depth == 0:
                            break
                        e += 1
                    a, b = caret, e
                edits.append(wrap(text, a, b, to))
                continue
            m = re.match(r"(?:C-style cast from '(?:const )?void' to '([^']+)'|cannot cast from type '(?:float|double|long double|void)' to pointer type '([^']+)')", msg)
            if m and ranges:
                l1, c1, l2, c2 = ranges[0]
                a, b = offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1
                callee = callee_in(text, a, b, members=True)
                r = retype(text, a, b, m.group(1) or m.group(2))
                if r and (not callee or r[0] < callee[0]):
                    repl.append(r)
                elif callee:
                    edits.append((callee[0], callee[1], f"(({m.group(1) or m.group(2)} (*)(FD_ANYARGS))", ")"))
                elif text[a] == "(":
                    close = matching(text, a)
                    if close is not None and close < b:
                        repl.append((a, b, f"__tailcall_value({m.group(1) or m.group(2)}, {text[close + 1: b].strip()})"))
                continue
            m = re.match(r"no viable conversion from returned value of type '__regs_t' to function return type '([^']+)'", msg)
            if m and ranges:
                l1, c1, l2, c2 = ranges[0]
                to = m.group(1)
                edits.append((offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1, f"(({to})(uint64_t)(" if "*" in to else f"(({to})(", ").reg[0])"))
                continue
            if msg.startswith("incompatible operand types") and len(ranges) == 2:
                tm = re.findall(r"'([^']+)'", msg)
                l1, c1, l2, c2 = ranges[1]
                a, b = offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1
                if tm and "*" in tm[0]:
                    edits.append(wrap(text, a, b, tm[0]))
                continue
            m = re.match(r"invalid operands to binary expression \('([^']+)'(?: \(aka '[^']+'\))? and '([^']+)'", msg)
            if m and len(ranges) == 2 and "void" in (m.group(1), m.group(2)):
                l1, c1, l2, c2 = ranges[0 if m.group(1) == "void" else 1]
                a, b = offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1
                callee = callee_in(text, a, b, members=True)
                r = retype(text, a, b, "uint64_t")
                if r and (not callee or r[0] < callee[0]):
                    repl.append(r)
                elif callee:
                    edits.append((callee[0], callee[1], "((uint64_t (*)(FD_ANYARGS))", ")"))
                else:
                    edits.append((a, b, "__tailcall_value(uint64_t, ", ")"))
                continue
            if m and len(ranges) == 2 and "*" in m.group(1) and "*" in m.group(2):
                at = offs[int(d.group("line")) - 1] + int(d.group("col")) - 1
                if text[at: at + 1] == "+":
                    l1, c1, l2, c2 = ranges[1]
                    edits.append((offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1, "((uint64_t)(", "))"))
                continue
            if m and len(ranges) == 2 and ("*" in m.group(1)) != ("*" in m.group(2)):
                l1, c1, l2, c2 = ranges[0 if "*" in m.group(1) else 1]
                edits.append((offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1, "((uint64_t)(", "))"))
                continue
            if msg.startswith(("arithmetic on a pointer to void", "arithmetic on a pointer to an incomplete type")):
                caret = offs[int(d.group("line")) - 1] + int(d.group("col")) - 1
                span = None
                if ranges:
                    l1, c1, l2, c2 = ranges[0]
                    if offs[l1 - 1] + c1 - 1 > caret:
                        span = (offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1)
                if span is None:
                    span = left_operand(text, caret)
                if span is None and ranges:
                    l1, c1, l2, c2 = ranges[0]
                    span = (offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1)
                if span and not text.startswith("((char *)(", span[0]):
                    edits.append((span[0], span[1], "((char *)(", "))"))
                continue
            if msg.startswith("comparison between pointer and integer") and len(ranges) == 2:
                tm = re.findall(r"'([^']+)'", msg)
                side = 0 if tm and "*" in tm[0] else 1
                l1, c1, l2, c2 = ranges[side]
                edits.append((offs[l1 - 1] + c1 - 1, offs[l2 - 1] + c2 - 1, "((uint64_t)(", "))"))
                continue
            if msg.startswith(("no matching function for call to", "no matching member function for call to")):
                for note in diags[k + 1:]:
                    if note.group("kind") != "note":
                        break
                    m = ARG_RE.search(note.group("msg"))
                    if not m and re.search(r"requires \d+ arguments?, but \d+ (?:was|were) provided|requires (?:at least|at most|single argument)", note.group("msg")):
                        at = offs[int(d.group("line")) - 1] + int(d.group("col")) - 1
                        nm = re.match(r"[A-Za-z_]\w*", text[at:])
                        if not nm or text[at - 1: at] in (">", "."):
                            break
                        name = nm.group()
                        ret = "uint64_t"
                        try:
                            with open(note.group("file")) as hf:
                                decl = hf.read().split("\n")[int(note.group("line")) - 1]
                            head = decl.split(name + "(", 1)[0].replace('extern "C"', "").replace("__vectorcall", "").strip()
                            if head:
                                ret = head
                        except (OSError, IndexError):
                            pass
                        edits.append((at, at + len(name), f"(({ret} (*)(FD_ANYARGS))", ")"))
                        break
                    if not m:
                        continue
                    to = m.group(1) or m.group(3)
                    idx = int(m.group(2) or m.group(4)) - 1
                    at = offs[int(d.group("line")) - 1] + int(d.group("col")) - 1
                    paren = text.find("(", at)
                    args = split_args(text, paren + 1) if paren >= 0 else None
                    if args and idx < len(args):
                        a, b = args[idx]
                        while a < b and text[a] == " ":
                            a += 1
                        got = re.search(r"no known conversion from '([^']+)'", note.group("msg"))
                        edits.append(wrap(text, a, b, to, got.group(1) if got else ""))
                    break
                continue
            m = re.match(r"use of undeclared identifier '([A-Za-z_]\w*)'", msg)
            if m:
                undeclared.add(m.group(1))
        if not edits and not undeclared and not repl:
            return False, rnd
        if repl:
            last = len(text) + 1
            for a, b, new in sorted(set(repl), reverse=True):
                if b <= last:
                    text = text[:a] + new + text[b:]
                    last = a
            edits = []
            undeclared = set()
        seen = set()
        inserts = []
        for a, b, pre, post in edits:
            if (a, b) in seen:
                continue
            seen.add((a, b))
            inserts.append((b, 0, post))
            inserts.append((a, 1, pre))
        inserts.sort(key=lambda x: (x[0], x[1]), reverse=True)
        for pos, _, s in inserts:
            text = text[:pos] + s + text[pos:]
        if undeclared:
            last = text.rfind("#include")
            cut = text.find("\n", last) + 1 if last >= 0 else 0
            protos = []
            for n in sorted(undeclared):
                dm = re.search(rf"^(?![ #])([^\n;]*\b{n}\([^\n;]*\))\n\{{", text, re.M) if cpp else None
                protos.append(f'extern "C" {dm.group(1)};\n' if dm else f"uint64_t {n}(FD_ANYARGS);\n")
            text = text[:cut] + "".join(protos) + text[cut:]
        text = undouble(text)
        with open(path, "w") as f:
            f.write(text)
    return False, rounds


def main():
    root = os.path.abspath(sys.argv[1])
    paths = sys.argv[2:]
    ok = 0
    for rel in paths:
        good, rnd = repair(os.path.join(root, rel), root)
        ok += good
        print(f"{rel} {'ok' if good else 'fail'} rounds {rnd}", flush=True)
    print(f"{ok}/{len(paths)} compile", file=sys.stderr)


if __name__ == "__main__":
    main()

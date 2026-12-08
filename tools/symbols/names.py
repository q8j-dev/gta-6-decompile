import os
import re
import sys
import json
import bisect
import collections

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "fdc"))
import tree_run

EXPORT = os.environ.get("FD_EXPORT") or os.path.join(ROOT, "build", "export")
OUT = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(ROOT, "src")
PROJECT = os.path.join(OUT, "game.fdproj", "annotations.jsonl")
BY = "names.py"
VPTR_RE = re.compile(r"\*\(ptr_u \*\)&(g_[0-9a-f]+) = \(void \*\)&g_([0-9a-f]+);")
CALL_RE = re.compile(r"\b(sub_[0-9a-f]+|class_[0-9a-f]+__\w+)\(")
STR_CALL_RE = re.compile(r"&(g_[0-9a-f]+)\)*(?:->\w+)?\(\"([A-Za-z][A-Za-z0-9 _]{2,48})\"")
ASYNC_RE = re.compile(r"^X[A-Za-z]+Async$")
PLACEHOLDER_RE = re.compile(r"^(?:sub_[0-9a-f]+|class_[0-9a-f]+__vf\d+)$")
QUAL_RE = re.compile(r"^(?:virtual )?((?:[A-Za-z_]\w*::)+~?[A-Za-z_]\w*)$")
METHOD_RE = re.compile(r"^The method (instance::)?((?:\w+::)*\w+)::(\w+)\(\)")
ZLIB_INFLATE = {"invalid block type", "invalid stored block lengths", "too many length or distance symbols", "invalid code lengths set",
                "invalid bit length repeat", "invalid literal/lengths set", "invalid distances set", "invalid literal/length code",
                "invalid distance code", "invalid distance too far back", "incorrect header check", "unknown compression method",
                "invalid window size", "incorrect data check", "incorrect length check"}
HAL_RE = re.compile(r"^(?:virtual Scaleform::Render::)?HAL::(\w+)$")


def read_tsv(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        head = f.readline().rstrip("\n").split("\t")
        for line in f:
            yield dict(zip(head, line.rstrip("\n").split("\t")))


def pascal(text):
    words = re.split(r"[^A-Za-z0-9]+", text)
    out = "".join(w[:1].upper() + w[1:] for w in words if w)
    return out if out and not out[0].isdigit() else None


class Bodies:
    def __init__(self):
        self.addr = {}
        self.name = {}
        for r in read_tsv(os.path.join(EXPORT, "index.tsv")):
            a = int(r["address"], 16)
            self.addr[r["c_name"]] = a
            self.name[a] = r["c_name"]
        rows = [line.rstrip("\n").split("\t") for line in open(os.path.join(ROOT, "build", "srctree.tsv"))][1:]
        self.files = [(int(r[3], 16), int(r[4], 16), r[0], r[5]) for r in rows]
        self.files.sort()
        self.firsts = [f[0] for f in self.files]
        self.cache = {}

    def path_of(self, a):
        i = bisect.bisect_right(self.firsts, a) - 1
        while i >= 0:
            lo, hi, path, listed = self.files[i]
            if lo <= a <= hi:
                return path
            i -= 1
            if i >= 0 and self.files[i][1] < a and not self.files[i][3]:
                break
        return None

    def body(self, name):
        a = self.addr.get(name)
        if a is None:
            return None
        path = self.path_of(a)
        if path is None:
            return None
        if path not in self.cache:
            if len(self.cache) > 4096:
                self.cache.clear()
            with open(os.path.join(SRC, path), errors="replace") as f:
                lines = f.read().split("\n")
            self.cache[path] = (lines, tree_run.def_lines(lines, set(self.addr)))
        lines, spans = self.cache[path]
        if name not in spans:
            return None
        s, e = spans[name]
        return "\n".join(lines[s:e])


VERB_RE = re.compile(r"^(?:Get|Set|Is|Has|Can|Do|Add|Remove|Update|Create|Delete|Find|On|Send|Query|Load|Save)[A-Z]")
TYPE_RE = re.compile(r"^\S.*\bclass_([0-9a-f]+)(?:::|__)vf(\d+)\(void\)\n\{\n    return (?:\(\w+(?: \*)?\))?\"([A-Za-z][A-Za-z0-9_]{2,48})\";\n\}", re.M)


def type_name_classes():
    hits = collections.defaultdict(dict)
    for root, _, files in os.walk(SRC):
        for fn in files:
            if not fn.endswith((".c", ".cpp")):
                continue
            with open(os.path.join(root, fn), errors="replace") as f:
                text = f.read()
            if "return (uint64_t)\"" not in text and "return \"" not in text:
                continue
            for v, slot, name in TYPE_RE.findall(text):
                hits[int(slot)][int(v, 16)] = name
    out = {}
    for slot, by_cls in hits.items():
        names = list(by_cls.values())
        if len(by_cls) < 3 or len(set(names)) < len(names) * 0.9:
            continue
        if sum(1 for n in names if VERB_RE.match(n)) > len(names) / 3:
            continue
        for v, name in by_cls.items():
            if names.count(name) > 1 or VERB_RE.match(name):
                continue
            full = f"rage::{name}" if re.match(r"^[a-z]{2,5}[A-Z_]", name) else name
            out[v] = (full, f"its virtual method {slot} returns the type name \"{name}\", as {len(by_cls) - 1} other classes' do with theirs")
    return out


def main():
    b = Bodies()
    tables = {}
    for r in read_tsv(os.path.join(EXPORT, "classes.tsv")):
        for t in r["tables"].split(","):
            if t.endswith("@0x0"):
                tables[int(t[:-4], 16)] = r
    records = []
    gnames = {}
    cls_names = collections.defaultdict(set)
    inits = [int(r["function"], 16) for r in read_tsv(os.path.join(OUT, "initializers.tsv"))]
    for a in inits:
        n = b.name.get(a)
        text = b.body(n) if n else None
        if not text:
            continue
        parts = [text]
        seen = {n}
        frontier = [text]
        for _ in range(2):
            nxt = []
            for t0 in frontier:
                for callee in CALL_RE.findall(t0)[:8]:
                    if callee in seen:
                        continue
                    seen.add(callee)
                    t = b.body(callee)
                    if t:
                        parts.append(t)
                        nxt.append(t)
            frontier = nxt
        allt = "\n".join(parts)
        found = {}
        for g, s in STR_CALL_RE.findall(allt):
            found.setdefault(g, s)
        vt = {}
        for g, v in VPTR_RE.findall(allt):
            vt[g] = int(v, 16)
        for g, s in found.items():
            p = pascal(s)
            if not p:
                continue
            gnames.setdefault(g, (p, s, n, vt.get(g)))
    used = set()
    per_init = collections.Counter(v[2] for v in gnames.values())
    for g, (p, s, init, v) in sorted(gnames.items()):
        name = f"g_{p}"
        k = 2
        while name in used:
            name = f"g_{p}_{k}"
            k += 1
        used.add(name)
        records.append({"global": "0x" + g[2:], "name": name, "by": BY,
                        "note": f"inferred: its initializer {init} constructs it with the name \"{s}\""})
        if per_init[init] == 1:
            records.append({"func": hex(b.addr[init]), "name": f"dynamic_initializer_for_{name}", "by": BY,
                            "note": f"inferred: .CRT$XCU initializer that constructs {name}"})
        if v is not None and v in tables and tables[v]["name_source"] == "address":
            cls_names[v].add(p)
    for r in read_tsv(os.path.join(EXPORT, "strings.tsv")):
        if r["referenced"] != "yes":
            continue
        text = r["text"].lstrip("u").strip('"')
        users = [u for u in r["functions"].split(",") if u]
        if len(users) == 1 and ASYNC_RE.match(text):
            m = re.match(r"^class_([0-9a-f]+)__vf\d+$", users[0])
            if m:
                cls_names[int(m.group(1), 16)].add(text[:-5] + "Task")
    current = set(b.addr)
    fixed_cls = {}
    fn_names = {}
    for r in read_tsv(os.path.join(EXPORT, "strings.tsv")):
        if r["referenced"] != "yes":
            continue
        text = r["text"].lstrip("u").strip('"')
        users = [u for u in r["functions"].split(",") if u]
        if len(users) != 1 or not PLACEHOLDER_RE.match(users[0]):
            continue
        u = users[0]
        m = HAL_RE.match(text)
        cm = re.match(r"^class_([0-9a-f]+)__vf\d+$", u)
        if m and cm:
            v = int(cm.group(1), 16)
            fn_names.setdefault(u, ((v, m.group(1)), f"its profiler marker is \"{text}\""))
            if text.startswith("virtual Scaleform::Render::HAL::"):
                fixed_cls[v] = ("Scaleform::Render::HAL", f"its virtual method's marker is \"{text}\"")
            continue
        m = QUAL_RE.match(text)
        if m and "lambda" not in text:
            fn_names.setdefault(u, (m.group(1), f"its log string spells \"{text[:80]}\""))
            continue
        m = METHOD_RE.match(text)
        if m:
            cls, meth = m.group(2), m.group(3)
            cls = re.sub(r"^class_::", "Classes::", cls)
            if m.group(1):
                cls = "Instances::" + cls
            fn_names.setdefault(u, (f"Scaleform::GFx::AS3::{cls}::{meth}", f"its message names it: \"{text[:80].strip()}\""))
            continue
    zstr = collections.defaultdict(set)
    for r in read_tsv(os.path.join(EXPORT, "strings.tsv")):
        text = r["text"].strip('"')
        if text in ZLIB_INFLATE:
            for u in r["functions"].split(","):
                if u:
                    zstr[u].add(text)
    inflate = [u for u, t in zstr.items() if len(t) >= 8]
    if len(inflate) == 1:
        u = inflate[0]
        fn_names[u] = ("inflate", "zlib inflate(): it reports " + ", ".join(sorted(zstr[u])[:3]))
        callees = set()
        for r in read_tsv(os.path.join(EXPORT, "xrefs.tsv")):
            if r["name"] == u and ("call" in r["kind"] or "tail" in r["kind"]) and r["target"] in b.addr:
                callees.add(r["target"])
        fast = [c for c in callees if "invalid distance too far back" in zstr.get(c, ())]
        if len(fast) == 1:
            fn_names[fast[0]] = ("inflate_fast", "zlib inflate_fast(): called by inflate and reports \"invalid distance too far back\"")
            after = sorted(a for a in b.name if a > b.addr[fast[0]])[:1]
            if after and b.name[after[0]] in callees:
                fn_names[b.name[after[0]]] = ("inflate_table", "zlib inflate_table(): called by inflate, linked right after inflate_fast as inftrees.c follows inffast.c")
    hal = [v for v in {k[0] for k, _ in fn_names.values() if isinstance(k, tuple)} if v not in fixed_cls]
    for v in hal:
        fixed_cls[v] = ("Scaleform::Render::D3D12::HAL", "derives from Scaleform::Render::HAL and its methods carry HAL:: profiler markers")
    cls_label = {v: n for v, (n, _) in fixed_cls.items()}
    seen_fn = set()
    for u, (name, why) in sorted(fn_names.items()):
        if isinstance(name, tuple):
            v, meth = name
            name = f"{cls_label.get(v, 'class_%x' % v)}::{meth}"
        base = name
        k = 2
        while name in seen_fn:
            name = f"{base}_{k}"
            k += 1
        seen_fn.add(name)
        records.append({"func": hex(b.addr[u]), "name": name, "by": BY, "note": f"inferred: {why}"})
    for v, (name, why) in fixed_cls.items():
        if v in tables and tables[v]["name_source"] == "address":
            records.append({"class": hex(v), "name": name, "by": BY, "note": f"inferred: {why}"})
            cls_names.pop(v, None)
    for v, (name, why) in type_name_classes().items():
        if v in tables and tables[v]["name_source"] == "address" and v not in fixed_cls:
            records.append({"class": hex(v), "name": name, "by": BY, "note": f"inferred: {why}"})
            cls_label[v] = name
            cls_names.pop(v, None)
            fixed_cls[v] = (name, why)
    taken = set(cls_label.values())
    named = len(fixed_cls)
    for v, ps in sorted(cls_names.items()):
        if v not in tables or tables[v]["name_source"] != "address":
            continue
        if len(ps) == 1:
            p = next(iter(ps))
            name = p if p.endswith("Task") else "C" + p
            why = f"objects of it are named \"{p}\"" if not p.endswith("Task") else f"its virtual method calls {p[:-4]}Async"
        elif any(x.endswith("Task") for x in ps):
            continue
        else:
            suffix = os.path.commonprefix([x[::-1] for x in ps])[::-1]
            m = re.search(r"[A-Z][a-z]+$", suffix)
            if not m:
                continue
            name = "C" + m.group(0)
            why = "objects of it are named " + ", ".join(sorted(ps)[:4])
        if name.endswith("Task") and not name.startswith("C"):
            name = "C" + name
        k = 2
        base = name
        while name in taken:
            name = f"{base}_{k}"
            k += 1
        taken.add(name)
        records.append({"class": hex(v), "name": name, "by": BY, "note": f"inferred: {why}"})
        named += 1
    keep = []
    if os.path.exists(PROJECT):
        with open(PROJECT) as f:
            for line in f:
                try:
                    r = json.loads(line)
                except ValueError:
                    continue
                if r.get("by") != BY:
                    keep.append(line.rstrip("\n"))
    with open(PROJECT, "w") as f:
        for line in keep:
            f.write(line + "\n")
        for r in records:
            f.write(json.dumps(r, separators=(",", ":")) + "\n")
    print(f"globals {len(gnames)} classes {named} functions {len(fn_names)} records {len(records)}", file=sys.stderr)


if __name__ == "__main__":
    main()

import os
import sys
import json
import re
import struct
import subprocess
import collections

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pipeline
import coff
import diff

import pefile

ROOT = pipeline.ROOT
BIN = pipeline.LLVM_BIN
SRC_REL = "linker/import_thunks.c"
TAIL_REL = "linker/import_tail_calls.c"


def thunk_rows():
    rows = []
    with open(os.path.join(pipeline.EXPORT, "index.tsv")) as f:
        head = f.readline().rstrip("\n").split("\t")
        for line in f:
            r = dict(zip(head, line.rstrip("\n").split("\t")))
            if r["source"] == "import":
                rows.append((int(r["address"], 16), int(r["size"]), r["name"]))
    return rows


def iat_names():
    out = {}
    with open(os.path.join(ROOT, "tools", "symbols", "imports.tsv")) as f:
        f.readline()
        for line in f:
            iat, dll, name = line.split("\t")[:3]
            out[int(iat, 16)] = (dll, name)
    return out


def jump_target(code, va):
    if code[:3] == b"\x48\xff\x25":
        return va + 7 + struct.unpack("<i", code[3:7])[0]
    if code[:2] == b"\xff\x25":
        return va + 6 + struct.unpack("<i", code[2:6])[0]
    return None


def main():
    img = pipeline.Image()
    res = pipeline.Resolver(img, pipeline.pickle.load(open(os.path.join(pipeline.DBDIR, "names.pkl"), "rb")))
    iats = iat_names()
    rows = thunk_rows()
    want = []
    for a, size, name in rows:
        code = img.read(a, size)
        t = jump_target(code, a)
        if t not in iats:
            print(f"0x{a:x} {name}: no import slot", file=sys.stderr)
            continue
        want.append((a, size, name, t) + iats[t])
    tail = [w for w in want if img.read(w[0], 3) == b"\x48\xff\x25"]
    want = [w for w in want if img.read(w[0], 3) != b"\x48\xff\x25"]
    src = os.path.join(pipeline.ROOT, "src", SRC_REL)
    os.makedirs(os.path.dirname(src), exist_ok=True)
    with open(os.path.join(pipeline.ROOT, "src", "include", "imports.h")) as f:
        declared = set(re.findall(r"\b([A-Za-z_]\w*)\s*\(", f.read()))
    link = {}
    for w in want:
        dll, n = w[4], w[5]
        if n.startswith("#"):
            link[(dll, n)] = "fd_ord_" + re.sub(r"\W", "_", os.path.splitext(dll)[0]) + "_" + n[1:]
        else:
            link[(dll, n)] = n
    decls = []
    refs = []
    for k, (dll, n) in enumerate(sorted(link, key=lambda x: link[x])):
        sym = link[(dll, n)]
        if re.fullmatch(r"[A-Za-z_]\w*", sym) and sym in declared:
            refs.append(sym)
        else:
            c = sym if re.fullmatch(r"[A-Za-z_]\w*", sym) else f"fd_import_{k}"
            decls.append(f'extern void {c}(void) __asm__("{sym}");' if c != sym else f"extern void {c}(void);")
            refs.append(c)
    with open(src, "w") as f:
        f.write('#include "imports.h"\n\n' + "\n".join(decls) + "\n\nvoid *const fd_import_thunks[] = {\n")
        f.write("".join(f"    (void *){r},\n" for r in refs) + "};\n")
    tmp = os.path.join(ROOT, "build", "thunks")
    os.makedirs(tmp, exist_ok=True)
    obj = os.path.join(tmp, "import_thunks.obj")
    subprocess.run([pipeline.CLANG] + pipeline.BASE_FLAGS + pipeline.DEFAULT_OPT + ["-x", "c", "-I", os.path.join(pipeline.ROOT, "src", "include"),
                    src, "-o", obj], check=True)
    by_dll = collections.defaultdict(set)
    for w in want:
        by_dll[w[4]].add((link[(w[4], w[5])], w[5]))
    libs = []
    for dll, syms in sorted(by_dll.items()):
        base = os.path.splitext(dll)[0]
        d = os.path.join(tmp, base + ".def")
        with open(d, "w") as f:
            f.write(f"LIBRARY {dll}\nEXPORTS\n" + "".join(f"  {sym} @{n[1:]} NONAME\n" if n.startswith("#") else f"  {sym}\n" for sym, n in sorted(syms)))
        lib = os.path.join(tmp, base + ".lib")
        subprocess.run([os.path.join(BIN, "llvm-dlltool"), "-m", "i386:x86-64", "-d", d, "-l", lib], check=True)
        libs.append(lib)
    out = os.path.join(tmp, "import_thunks.dll")
    subprocess.run([os.path.join(BIN, "lld-link"), "/dll", "/noentry", "/nodefaultlib", obj] + libs + ["/out:" + out], check=True)
    pe = pefile.PE(out)
    base = pe.OPTIONAL_HEADER.ImageBase
    slot = {}
    for e in pe.DIRECTORY_ENTRY_IMPORT:
        for i in e.imports:
            slot[i.address] = (e.dll.decode(), i.name.decode() if i.name else f"#{i.ordinal}")
    text = next(s for s in pe.sections if s.Name.rstrip(b"\0") == b".text")
    data = text.get_data()
    tva = base + text.VirtualAddress
    thunk = {}
    for off in range(len(data) - 5):
        if data[off: off + 2] == b"\xff\x25":
            va = tva + off
            t = jump_target(data[off: off + 6], va)
            if t in slot:
                thunk[(slot[t][0].lower(), slot[t][1])] = (va, bytes(data[off: off + 6]), t)
    orig_slot = {(w[4].lower(), w[5]): w[3] for w in want}
    results = []
    for a, size, name, t, dll, iname in want:
        key = (dll.lower(), iname)
        if key not in thunk:
            results.append({"addr": a, "ok": False, "score": 0.0, "exact": False, "tu": SRC_REL, "error": "lld made no thunk"})
            continue
        va, code_c, tc_slot = thunk[key]
        to, mo = diff.tokens_original(img.read(a, size), a, res.addr_token)
        tc, mc = diff.tokens_original(code_c, va, lambda x, op="", s=tc_slot, o=orig_slot[key]: res.addr_token(o, op) if x == s else f"A:{x:x}")
        s = diff.score(to, tc)
        results.append({"addr": a, "ok": True, "score": round(s, 3), "exact": mo == mc and to == tc, "n_orig": len(to), "n_comp": len(tc),
                        "size_comp": len(code_c), "tu": SRC_REL, "final": True})
    results += tail_calls(img, res, tail, tmp)
    path = os.path.join(pipeline.ROOT, "build", "results", "thunks.jsonl")
    with open(path, "w") as f:
        for r in results:
            f.write(json.dumps(r) + "\n")
    ok = sum(r["ok"] for r in results)
    print(f"thunks {len(rows)} linker {len(want)} tail calls {len(tail)} scored {ok} exact {sum(r['exact'] for r in results)} avg {sum(r['score'] for r in results) / max(1, len(results)):.2f}", file=sys.stderr)


def tail_calls(img, res, tail, tmp):
    lines = ['#include "fd_prelude.h"', ""]
    seen = {}
    for a, size, name, t, dll, iname in tail:
        sym = "fd_ord_" + re.sub(r"\W", "_", os.path.splitext(dll)[0]) + "_" + iname[1:] if iname.startswith("#") else iname
        res.name2addr["__imp_" + sym] = t
        if sym not in seen:
            c = sym if re.fullmatch(r"[A-Za-z_]\w*", sym) else f"fd_import_tail_{len(seen)}"
            seen[sym] = c
            lines.append(f'__declspec(dllimport) void {c}(void){"" if c == sym else f" __asm__({chr(34)}{sym}{chr(34)})"};')
    lines.append("")
    for a, size, name, t, dll, iname in tail:
        sym = "fd_ord_" + re.sub(r"\W", "_", os.path.splitext(dll)[0]) + "_" + iname[1:] if iname.startswith("#") else iname
        lines.append(f"void sub_{a:x}(void)\n{{\n    {seen[sym]}();\n}}\n")
    src = os.path.join(pipeline.ROOT, "src", TAIL_REL)
    os.makedirs(os.path.dirname(src), exist_ok=True)
    with open(src, "w") as f:
        f.write("\n".join(lines))
    obj = os.path.join(tmp, "import_tail_calls.obj")
    subprocess.run([pipeline.CLANG] + pipeline.BASE_FLAGS + pipeline.DEFAULT_OPT + ["-x", "c", "-I", os.path.join(pipeline.ROOT, "src", "include"),
                    src, "-o", obj], check=True)
    with open(obj, "rb") as f:
        o = coff.Coff(f.read())
    out = []
    for a, size, name, t, dll, iname in tail:
        r = pipeline.compare(res, img, a, size, o, f"sub_{a:x}")
        r.update({"addr": a, "ok": "error" not in r, "tu": TAIL_REL, "final": True})
        out.append(r)
    return out


if __name__ == "__main__":
    main()

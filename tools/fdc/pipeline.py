import os
import re
import sys
import glob
import json
import mmap
import time
import pickle
import hashlib
import tempfile
import subprocess
import multiprocessing as mp

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coff
import diff
import types_index

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXE = os.path.join(ROOT, "executable", "game_scarlett_master.exe")
EXPORT = os.environ.get("FD_EXPORT") or os.path.join(ROOT, "build", "export")
DBDIR = os.environ.get("FD_DB") or os.path.join(ROOT, "build", "db")


# clang 19.1.7: FD_CLANG, the toolchain unpacked in the repo, else LLVM's default install directory.
def _find_clang():
    exe = ".exe" if os.name == "nt" else ""
    candidates = [
        os.environ.get("FD_CLANG"),
        os.path.join(ROOT, "toolchain", "LLVM-19.1.7-macOS-ARM64", "bin", "clang" + exe),
        *sorted(glob.glob(os.path.join(ROOT, "toolchain", "LLVM-19.1.7*", "bin", "clang" + exe))),
        r"C:\Program Files\LLVM\bin\clang.exe" if os.name == "nt" else None,
    ]
    for path in candidates:
        if path and os.path.isfile(path):
            return path
    return os.path.join(ROOT, "toolchain", "LLVM-19.1.7-macOS-ARM64", "bin", "clang")


CLANG = _find_clang()
LLVM_BIN = os.path.dirname(CLANG)
INCLUDE = os.path.join(ROOT, "include")

BASE_FLAGS = ["--target=x86_64-pc-windows-msvc", "-std=gnu17", "-c", "-w", "-ffunction-sections",
              "-fno-ident", "-Wno-error=int-conversion", "-Wno-error=incompatible-pointer-types",
              "-Wno-error=implicit-function-declaration", "-Wno-error=incompatible-function-pointer-types",
              "-Wno-error=return-type", "-Wno-error=implicit-int"]
DEFAULT_OPT = ["-Os", "-march=znver2"]

IDENT_RE = re.compile(r"\b[A-Za-z_]\w*\b")
HEX_NAME_RE = re.compile(r"^(?:sub|g|nullsub|j)_([0-9a-f]{9,})$")


class Image:
    def __init__(self, path=EXE):
        import pefile
        self.f = open(path, "rb")
        self.mm = mmap.mmap(self.f.fileno(), 0, access=mmap.ACCESS_READ)
        pe = pefile.PE(data=self.mm, fast_load=True)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.secs = []
        for s in pe.sections:
            self.secs.append((self.base + s.VirtualAddress, s.Misc_VirtualSize, s.PointerToRawData,
                              s.SizeOfRawData, s.Name.rstrip(b"\0").decode()))

    def section_of(self, va):
        for start, vsize, ptr, rsize, name in self.secs:
            if start <= va < start + vsize:
                return name
        return None

    def read(self, va, n):
        for start, vsize, ptr, rsize, name in self.secs:
            if start <= va < start + vsize:
                o = va - start
                if o + n <= rsize:
                    return bytes(self.mm[ptr + o: ptr + o + n])
                avail = max(0, rsize - o)
                return bytes(self.mm[ptr + o: ptr + o + avail]) + b"\0" * (n - avail)
        return b""


class Ctx:
    def __init__(self, load_funcs=True):
        with open(os.path.join(DBDIR, "names.pkl"), "rb") as f:
            self.names = pickle.load(f)
        self.funcs = None
        if load_funcs:
            with open(os.path.join(DBDIR, "funcs.pkl"), "rb") as f:
                self.funcs = pickle.load(f)
            with open(os.path.join(DBDIR, "globals.pkl"), "rb") as f:
                self.globals = pickle.load(f)
            with open(os.path.join(DBDIR, "types.pkl"), "rb") as f:
                self.types = pickle.load(f)
            self.alias = {}
            for k, d in self.types.items():
                if k.startswith("m:") and not k.startswith("m:FD_") and len(d["struct_deps"]) == 1:
                    self.alias[k[2:]] = d["struct_deps"][0]
            self.protos = {}
            for a, fn in self.funcs.items():
                self.protos[fn["c_name"]] = fn["proto"]


def build_names():
    with open(os.path.join(DBDIR, "funcs.pkl"), "rb") as f:
        funcs = pickle.load(f)
    name2addr = {}
    for a, fn in funcs.items():
        name2addr[fn["c_name"]] = a
    with open(os.path.join(EXPORT, "index.tsv"), encoding="utf-8") as f:
        f.readline()
        for line in f:
            v = line.split("\t")
            name2addr.setdefault(v[5], int(v[0], 16))
    with open(os.path.join(EXPORT, "globals.tsv"), encoding="utf-8") as f:
        f.readline()
        for line in f:
            v = line.split("\t")
            name2addr.setdefault(v[1], int(v[0], 16))
    strings = set()
    with open(os.path.join(EXPORT, "strings.tsv"), encoding="utf-8") as f:
        f.readline()
        for line in f:
            strings.add(int(line.split("\t", 1)[0], 16))
    with open(os.path.join(DBDIR, "names.pkl"), "wb") as f:
        pickle.dump({"name2addr": name2addr, "strings": strings}, f, protocol=pickle.HIGHEST_PROTOCOL)


MEMSIZE = {"byte": 1, "word": 2, "dword": 4, "qword": 8, "xmmword": 16, "ymmword": 32}
SIZE_RE = re.compile(r"\b(byte|word|dword|qword|xmmword|ymmword) ptr \[rip")


class Resolver:
    def __init__(self, img, names):
        self.img = img
        self.name2addr = names["name2addr"]
        self.strings = names["strings"]

    def addr_token(self, t, op=""):
        sec = self.img.section_of(t)
        if t in self.strings:
            raw = self.img.read(t, 48)
            return "S:" + raw.split(b"\0", 1)[0].hex()
        if sec == ".rdata":
            m = SIZE_RE.search(op)
            if m:
                return "C:" + self.img.read(t, MEMSIZE[m.group(1)])[::-1].hex()
        return f"A:{t:x}"



def compiled_resolver(res, obj):
    def resolve(name, sym, addend, op=""):
        if name.startswith(("__real@", "__xmm@", "__ymm@")):
            return "C:" + name.split("@", 1)[1].lower()
        name = coff.plain_name(name)
        a = res.name2addr.get(name)
        if a is None and name.startswith("?"):
            mm = coff.MEMBER_RE.match(name)
            if mm:
                a = res.name2addr.get(mm.group(2) + "__" + mm.group(1), res.name2addr.get(mm.group(1)))
        if a is None:
            m = HEX_NAME_RE.match(name)
            if m:
                a = int(m.group(1), 16)
        if a is not None:
            t = a + addend
            if t in res.strings:
                return res.addr_token(t)
            return res.addr_token(t, op)
        if sym is not None and sym["sec"] > 0:
            data = obj.section_bytes(sym["sec"] - 1)
            start = sym["value"] + addend
            return "S:" + bytes(data[start:start + 48]).split(b"\0", 1)[0].hex()
        return "X:" + name
    return resolve


DEF_STRUCT_RE = re.compile(r"^(?:struct|union)\s+(\w+)\s*\{", re.M)
CALLEE_RE = re.compile(r"\b([A-Za-z_]\w*)\s*\(")


class UnitState:
    def __init__(self):
        self.structs = set()
        self.overrides = {}
        self.rounds = 0


def _vtbl_names(names):
    return {n + "_vtbl" for n in names}


def build_unit(ctx, fn, state=None):
    state = state or UnitState()
    text = fn["body"]
    idents = set(IDENT_RE.findall(text))
    own = set()
    decls = []
    me = fn["c_name"]
    for name in sorted(idents):
        if name == me:
            continue
        if name in state.overrides:
            decls.append(state.overrides[name])
            continue
        p = ctx.protos.get(name)
        if p is not None:
            decls.append(p)
            continue
        g = ctx.globals.get(name)
        if g is not None:
            decls.append(g)
    tnames = {n for n in idents if (("s:" + n) in ctx.types or ("m:" + n) in ctx.types) and n not in own}
    tnames |= {ctx.alias.get(n, n) for n in tnames}
    tnames |= {n for n in _vtbl_names(tnames | own) if ("s:" + n) in ctx.types}
    tnames |= {n for n in idents if n.startswith("FD_")}
    tnames |= state.structs
    tnames |= {n for n in _vtbl_names(state.structs) if ("s:" + n) in ctx.types}
    tdefs = types_index.closure(ctx.types, tnames, exclude=own)
    head = '#include "fd_prelude.h"\n#include "imports.h"\n' + tdefs + "\n" + "\n".join(decls) + "\n"
    return head + "\n" + text + "\n"


ERR_INCOMPLETE = re.compile(r"incomplete (?:definition of )?type '(?:struct|union) (\w+)'")
ERR_ARGS = re.compile(r"error: too (?:many|few) arguments to function call[^\n]*\n(?:.*\n)*?.*note: '(\w+)' declared here")
ERR_LINE = re.compile(r":(\d+):\d+: error: (.*)")


def fix_from_errors(ctx, fn, state, err, src):
    changed = False
    for m in ERR_INCOMPLETE.finditer(err):
        if m.group(1) not in state.structs and ("s:" + m.group(1)) in ctx.types:
            state.structs.add(m.group(1))
            changed = True
    for m in ERR_ARGS.finditer(err):
        name = m.group(1)
        p = state.overrides.get(name) or ctx.protos.get(name)
        if p:
            ret = p.split("(", 1)[0].rsplit(name, 1)[0].strip() or "uint64_t"
            new = f"{ret} {name}();"
            if state.overrides.get(name) != new:
                state.overrides[name] = new
                changed = True
    lines = src.split("\n")
    for m in ERR_LINE.finditer(err):
        msg = m.group(2)
        if msg.startswith("returning 'void' from a function") or "void value not ignored" in msg or "initializing" in msg and "'void'" in msg or "assigning to" in msg and "from incompatible type 'void'" in msg:
            ln = int(m.group(1)) - 1
            if 0 <= ln < len(lines):
                for name in CALLEE_RE.findall(lines[ln]):
                    p = state.overrides.get(name) or ctx.protos.get(name)
                    if p and p.startswith("void "):
                        new = "uint64_t " + p[5:]
                        state.overrides[name] = new
                        changed = True
    return changed


def unit_with_fixes(ctx, fn, flags, max_rounds=4):
    if not _worker:
        _init_worker()
    state = UnitState()
    for rnd in range(max_rounds):
        src = build_unit(ctx, fn, state)
        data, err = compile_unit(src, flags, _worker["tmp"], "u")
        if data is not None or not fix_from_errors(ctx, fn, state, err, src):
            return src
    return src


def run_rounds(ctx, addrs, flags, max_rounds=4, log=None):
    states = {a: UnitState() for a in addrs}
    results = {}
    pending = list(addrs)
    with pool() as p:
        for rnd in range(max_rounds):
            if not pending:
                break
            jobs = []
            srcs = {}
            for a in pending:
                fn = ctx.funcs[a]
                src = build_unit(ctx, fn, states[a])
                srcs[a] = src
                jobs.append((a, fn["size"], fn["c_name"], src, flags))
            nxt = []
            for r in p.imap_unordered(job, jobs, chunksize=8):
                a = r["addr"]
                r["src"] = srcs[a]
                results[a] = r
                if not r["ok"] and rnd + 1 < max_rounds:
                    if fix_from_errors(ctx, ctx.funcs[a], states[a], r.get("error", ""), srcs[a]):
                        nxt.append(a)
            if log:
                log(f"round {rnd}: {len(pending)} compiled, {sum(1 for a in pending if results[a]['ok'])} ok, {len(nxt)} retry")
            pending = nxt
    return results


_worker = {}


def load_shared():
    if "res" not in _worker:
        with open(os.path.join(DBDIR, "names.pkl"), "rb") as f:
            names = pickle.load(f)
        img = Image()
        _worker["res"] = Resolver(img, names)
        _worker["img"] = img


def _init_worker():
    load_shared()
    _worker["tmp"] = tempfile.mkdtemp(prefix="fdc_")


def compile_unit(src, flags, tmp, tag):
    cpath = os.path.join(tmp, f"{tag}.c")
    opath = os.path.join(tmp, f"{tag}.obj")
    with open(cpath, "w") as f:
        f.write(src)
    pre = ["-I", os.environ["FD_PRE_DIR"]] if os.environ.get("FD_PRE_DIR") else []
    p = subprocess.run([CLANG] + BASE_FLAGS + flags + pre + ["-I", EXPORT, "-I", DBDIR, "-I", INCLUDE, cpath, "-o", opath],
                       capture_output=True, text=True)
    if p.returncode != 0:
        return None, p.stderr
    with open(opath, "rb") as f:
        data = f.read()
    os.unlink(opath)
    os.unlink(cpath)
    return data, p.stderr


_FUNC_STARTS = []


def func_starts():
    if not _FUNC_STARTS:
        with open(os.path.join(EXPORT, "index.tsv")) as f:
            _FUNC_STARTS.append({int(line.split("\t", 1)[0], 16) for line in f if line.startswith("0x")})
    return _FUNC_STARTS[0]


def chunks(img, start, size):
    starts = func_starts()
    out = []
    queue = [start]
    left = size
    while queue and left > 0:
        pos = queue.pop(0)
        if any(a <= pos < a + n for a, n in out):
            continue
        end = pos
        for ins in diff._insns(img.read(pos, left), pos):
            if ins.mnemonic == "int3":
                break
            end = ins.address + ins.size
            if ins.mnemonic == "jmp" and re.fullmatch(r"0x[0-9a-f]+", ins.op_str):
                t = int(ins.op_str, 16)
                if t not in starts and not pos <= t < end:
                    queue.append(t)
            if end - pos >= left:
                break
        if end > pos:
            out.append((pos, end - pos))
            left -= end - pos
    return out


def compare(res, img, addr, size, obj, name):
    fn = obj.function(name)
    if fn is None:
        return {"score": 0.0, "exact": False, "error": "symbol not found"}
    code_c, relocs = fn
    code_o = img.read(addr, size)
    entry_jump = size > 6 and code_o[0] == 0xE9 and code_o[5] == 0xCC
    if entry_jump:
        to, mo = ["jmp body"], b""
        for start, n in chunks(img, addr + 5 + int.from_bytes(code_o[1:5], "little", signed=True), size - 5):
            t, m = diff.tokens_original(img.read(start, n), start, res.addr_token)
            to += t
            mo += bytes(m)
    else:
        to, mo = diff.tokens_original(code_o, addr, res.addr_token)
    tc, mc = diff.tokens_compiled(code_c, relocs, compiled_resolver(res, obj))
    s = diff.score(to, tc)
    return {"score": round(s, 3), "exact": not entry_jump and mo == mc and to == tc, "n_orig": len(to), "n_comp": len(tc),
            "size_comp": len(code_c)}


def job(args):
    addr, size, name, src, flags = args
    tmp = _worker["tmp"]
    t0 = time.time()
    data, err = compile_unit(src, flags, tmp, f"{addr:x}")
    if data is None:
        return {"addr": addr, "ok": False, "score": 0.0, "exact": False, "error": err[-2000:]}
    obj = coff.Coff(data)
    r = compare(_worker["res"], _worker["img"], addr, size, obj, name)
    r.update({"addr": addr, "ok": "error" not in r, "t": round(time.time() - t0, 3)})
    return r


def jobs(n=None):
    return max(1, min(n or 8, (os.cpu_count() or 4) - 2))


def pool(n=None):
    load_shared()
    ctx = mp.get_context("fork")
    return ctx.Pool(jobs(n), initializer=_init_worker)


if __name__ == "__main__":
    if sys.argv[1] == "names":
        build_names()

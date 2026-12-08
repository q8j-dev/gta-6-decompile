import os
import re
import sys
import glob
import bisect
import subprocess
import collections

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "fdc"))
import pipeline

BIN = pipeline.LLVM_BIN
LIB = glob.glob(os.path.join(ROOT, "toolchain", "*GDKX", "Microsoft GDK", "*", "windows", "lib", "x64", "Microsoft.Xbox.Services.143.C.lib"))
OBJDIR = os.path.join(ROOT, "build", "xsapi_objs")
SYM = os.path.join(ROOT, "tools", "symbols")
EXPORT = os.path.join(ROOT, "build", "export")
MIN_LEN = 6


def extract():
    os.makedirs(OBJDIR, exist_ok=True)
    if not glob.glob(os.path.join(OBJDIR, "*.obj")):
        subprocess.run([os.path.join(BIN, "llvm-ar"), "x", LIB[0]], cwd=OBJDIR, check=True)
    return sorted(glob.glob(os.path.join(OBJDIR, "*.obj")))


def source_path(obj):
    out = subprocess.run([os.path.join(BIN, "llvm-readobj"), "--codeview", obj], capture_output=True, text=True).stdout
    files = sorted(set(re.findall(r"FileID: (.*?) \(0x", out)))
    stem = os.path.splitext(obj.replace("\\", "/").split("/")[-1])[0].lower()
    for f in files:
        if os.path.splitext(f.replace("\\", "/").split("/")[-1])[0].lower() == stem and f.lower().endswith((".cpp", ".c", ".cc")):
            return f
    return None


def sections(data):
    import struct
    if data[:4] == b"\x00\x00\xff\xff" and struct.unpack_from("<H", data, 4)[0] >= 2:
        nsec = struct.unpack_from("<I", data, 44)[0]
        base = 56
    else:
        nsec = struct.unpack_from("<H", data, 2)[0]
        base = 20 + struct.unpack_from("<H", data, 16)[0]
    for i in range(nsec):
        off = base + 40 * i
        if off + 40 > len(data):
            break
        name, vsize, vaddr, rsize, rptr = struct.unpack_from("<8sIIII", data, off)
        yield name.rstrip(b"\0").decode("latin1"), data[rptr: rptr + rsize]


def strings_of(obj):
    with open(obj, "rb") as f:
        data = f.read()
    out = set()
    for name, blob in sections(data):
        if not name.startswith(".rdata") or not blob:
            continue
        for m in re.finditer(rb"[\x20-\x7e]{%d,}(?=\x00)" % MIN_LEN, blob):
            out.add(m.group().decode("ascii"))
        for m in re.finditer(rb"(?:[\x20-\x7e]\x00){%d,}(?=\x00\x00)" % MIN_LEN, blob):
            out.add(m.group().decode("utf-16-le"))
    return out


def literal(text):
    if text.startswith(("u\"", "L\"")):
        text = text[1:]
    if not (text.startswith("\"") and text.endswith("\"")):
        return None
    body = text[1:-1]
    try:
        return body.encode("latin1").decode("unicode_escape")
    except (UnicodeDecodeError, UnicodeEncodeError):
        return None


def main():
    objs = extract()
    owners = collections.defaultdict(set)
    paths = {}
    for o in objs:
        name = o.replace("\\", "/").split("/")[-1]
        paths[name] = source_path(o)
        for s in strings_of(o):
            owners[s].add(name)
    unique = {s: next(iter(v)) for s, v in owners.items() if len(v) == 1}
    tus = []
    with open(os.path.join(SYM, "tus.tsv")) as f:
        f.readline()
        for line in f:
            v = line.rstrip("\n").split("\t")
            tus.append((int(v[1], 16), int(v[2], 16)))
    firsts = [t[0] for t in tus]
    name2addr = {}
    with open(os.path.join(EXPORT, "index.tsv")) as f:
        head = f.readline().rstrip("\n").split("\t")
        for line in f:
            r = dict(zip(head, line.rstrip("\n").split("\t")))
            name2addr[r["c_name"]] = int(r["address"], 16)
    votes = collections.defaultdict(collections.Counter)
    proof = collections.defaultdict(set)
    with open(os.path.join(EXPORT, "strings.tsv")) as f:
        head = f.readline().rstrip("\n").split("\t")
        for line in f:
            r = dict(zip(head, line.rstrip("\n").split("\t")))
            text = literal(r.get("text", ""))
            if not text or text not in unique or not r.get("functions"):
                continue
            obj = unique[text]
            for fn in r["functions"].split(","):
                a = name2addr.get(fn)
                if a is None:
                    continue
                t = bisect.bisect_right(firsts, a) - 1
                votes[t][obj] += 1
                if len(proof[(t, obj)]) < 3:
                    proof[(t, obj)].add(text[:40])
    out = os.path.join(SYM, "xsapi_map.tsv")
    n = 0
    with open(out, "w") as f:
        f.write("first\tlast\tobject\tsource\tvotes\tstatus\tevidence\n")
        for t in sorted(votes):
            obj, k = votes[t].most_common(1)[0]
            total = sum(votes[t].values())
            status = "confirmed" if k >= 2 and k == total else "inferred"
            src = paths.get(obj) or "-"
            ev = f"{k}/{total} referenced strings occur only in {obj} of the PC Microsoft.Xbox.Services.143.C.lib (debug info source {src}): " + "; ".join(sorted(proof[(t, obj)]))
            f.write(f"0x{tus[t][0]:x}\t0x{tus[t][1]:x}\t{obj}\t{src}\t{k}\t{status}\t{ev}\n")
            n += 1
    print(f"objects {len(objs)} with source {sum(1 for p in paths.values() if p)} unique strings {len(unique)} mapped tus {n}", file=sys.stderr)


if __name__ == "__main__":
    main()

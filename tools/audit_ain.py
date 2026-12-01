import os
import zlib
import struct
import glob

BASE = r"d:\游戏移植\WESFGDSGDRGDR1\WESFGDSGDRGDR"
X4_HLL_DIR = r"d:\游戏移植\xsystem4\src\hll"

with open(os.path.join(BASE, "dohnadohna.ain"), "rb") as f:
    data = zlib.decompress(f.read()[16:])

def read_cstr(buf, off):
    end = buf.index(b"\x00", off)
    return buf[off:end].decode("cp932", errors="replace"), end + 1

def read_var_type(buf, off):
    d, s, rank = struct.unpack_from("<iii", buf, off)
    off += 12
    if rank:
        off = read_var_type(buf, off)
    return off

hll_off = data.find(b"HLL0")
off = hll_off + 4
nr_hll = struct.unpack_from("<I", data, off)[0]
off += 4

x4_hlls = {}
for p in glob.glob(os.path.join(X4_HLL_DIR, "*.c")):
    name = os.path.splitext(os.path.basename(p))[0]
    with open(p, "r", encoding="utf-8", errors="ignore") as f:
        x4_hlls[name] = f.read()

print(f"Total HLL libraries in dohnadohna.ain: {nr_hll}\n")
missing_libs = []
gap_details = []

for i in range(nr_hll):
    lib_name, off = read_cstr(data, off)
    nr_funcs = struct.unpack_from("<I", data, off)[0]
    off += 4
    funcs = []
    for j in range(nr_funcs):
        fn_name, off = read_cstr(data, off)
        off = read_var_type(data, off)
        nr_args = struct.unpack_from("<I", data, off)[0]
        off += 4
        for k in range(nr_args):
            arg_name, off = read_cstr(data, off)
            off = read_var_type(data, off)
        funcs.append(fn_name)

    if lib_name not in x4_hlls:
        missing_libs.append((lib_name, nr_funcs, funcs))
        status = "MISSING LIB"
    else:
        txt = x4_hlls[lib_name]
        miss = []
        todo = []
        for fn in funcs:
            if f"HLL_TODO_EXPORT({fn}," in txt or f"HLL_TODO_EXPORT({fn} " in txt:
                todo.append(fn)
            elif f"HLL_EXPORT({fn}," in txt or f"HLL_QUIET_UNIMPLEMENTED" in txt and fn in txt or f'"{fn}"' in txt:
                pass
            elif f"({fn}," in txt:
                pass
            else:
                miss.append(fn)
        impl = nr_funcs - len(miss) - len(todo)
        status = f"FOUND (impl:{impl}, todo:{len(todo)}, miss:{len(miss)})"
        if miss or todo:
            gap_details.append((lib_name, miss, todo))

    print(f"[{i:02d}] {lib_name:<28} ({nr_funcs:3d} funcs) -> {status}")

print("\n=== MISSING LIBRARIES ===")
for lib, cnt, funcs in missing_libs:
    print(f"  - {lib} ({cnt} funcs): {funcs[:8]}")

print("\n=== LIBRARIES WITH MISSING / TODO FUNCS ===")
for lib, miss, todo in gap_details:
    if miss:
        print(f"  - {lib} MISSING ({len(miss)}): {miss[:10]}")
    if todo:
        print(f"  - {lib} TODO ({len(todo)}): {todo[:10]}")

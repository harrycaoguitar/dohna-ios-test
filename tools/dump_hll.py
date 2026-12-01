import zlib, struct, sys

with open(r"d:\游戏移植\GameData_iPad\dohnadohna.ain", "rb") as f:
    data = zlib.decompress(f.read()[16:])

def read_cstr(buf, off):
    end = buf.index(b"\x00", off)
    return buf[off:end].decode("cp932", errors="replace"), end + 1

def read_var_type(buf, off):
    d, s, rank = struct.unpack_from("<iii", buf, off)
    off += 12
    sub = None
    if rank:
        sub, off = read_var_type(buf, off)
    return (d, s, sub), off

targets = set(sys.argv[1:]) if len(sys.argv) > 1 else {"HashMap", "String", "Int", "Float", "Delegate"}
hll_off = data.find(b"HLL0") + 4
nr_hll = struct.unpack_from("<I", data, hll_off)[0]
off = hll_off + 4
for i in range(nr_hll):
    lib, off = read_cstr(data, off)
    nf = struct.unpack_from("<I", data, off)[0]; off += 4
    if lib in targets:
        print(f"=== {lib} ({nf}) ===")
    for j in range(nf):
        fn, off = read_cstr(data, off)
        rt, off = read_var_type(data, off)
        na = struct.unpack_from("<I", data, off)[0]; off += 4
        args = []
        for k in range(na):
            an, off = read_cstr(data, off)
            at, off = read_var_type(data, off)
            args.append(f"{an}:{at[0]}")
        if lib in targets:
            print(f"  [{j:02d}] {fn}({', '.join(args)}) -> {rt[0]}")

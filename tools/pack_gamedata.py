"""
将原版目录精简为 iPad 侧载所需的最小运行资源包 (GameData)。
剔除 001.bin/002.bin、.bak 备份、修改器、MOD 备份等冗余文件，体积从 ~9GB 降至 ~3.6GB。
"""
import os
import shutil
import sys
import struct
import zlib

SRC_DIR = r"d:\游戏移植\WESFGDSGDRGDR1\WESFGDSGDRGDR"
DST_DIR = r"d:\游戏移植\GameData_iPad"

REQUIRED_FILES = [
    "AliceStart.ini",
    "dohnadohna.ain",
    "dohnadohnaEx.ex",
    "dohnadohnaCG.afa",
    "dohnadohnaPact.afa",
    "dohnadohnaSound.afa",
    "dohnadohnaVoice.afa",
    "Version.txt",
]

REQUIRED_DIRS = [
    "Data",
    "Movie",
]

def copy_cg_unlock(src_dir, dst_dir, dry_run=False):
    """Ship the CG seed separately from player saves; the launcher merges its keys."""
    src = os.path.join(src_dir, "官方中文版适用全CG存档", "AFCGMode.asd")
    if not os.path.isfile(src):
        raise FileNotFoundError(f"缺少 CG 解锁记录: {src}")
    replay_src = os.path.join(src_dir, "官方中文版适用全CG存档", "Collection.asd")
    if not os.path.isfile(replay_src):
        raise FileNotFoundError(f"缺少回想解锁记录: {replay_src}")
    with open(src, "rb") as f:
        data = f.read()
    if len(data) < 16 or data[:4] != b"PSR\0":
        raise ValueError(f"CG 解锁记录格式错误: {src}")
    version, raw_size, compressed_size = struct.unpack_from("<III", data, 4)
    raw = zlib.decompress(data[16:])
    if version != 0 or len(raw) != raw_size or len(data) != 16 + compressed_size:
        raise ValueError(f"CG 解锁记录长度错误: {src}")
    nr_integers, = struct.unpack_from("<I", raw)
    offset = 4 + nr_integers * 4
    nr_strings, = struct.unpack_from("<I", raw, offset)
    strings = raw[offset + 4:].split(b"\0")
    if strings[-1] != b"" or len(strings) != nr_strings + 1:
        raise ValueError(f"CG 解锁记录内容错误: {src}")
    keys = set(strings[:-1])
    # The supplied 2021 collection misses this image in the current Chinese AIN.
    # Confirm the real registration name exists before supplementing the old seed.
    with open(os.path.join(src_dir, "dohnadohna.ain"), "rb") as f:
        ain = zlib.decompress(f.read()[16:])
    for name in ("事件／败北／菊千代",):
        key = name.encode("gbk")
        if key not in ain:
            raise ValueError(f"游戏版本不匹配，缺少 CG 注册名: {name}")
        keys.add(key)
    payload = raw[:offset] + struct.pack("<I", len(keys)) + b"".join(k + b"\0" for k in sorted(keys))
    compressed = zlib.compress(payload, 9)
    data = b"PSR\0" + struct.pack("<III", 0, len(payload), len(compressed)) + compressed
    if not dry_run:
        dest = os.path.join(dst_dir, "UnlockData")
        os.makedirs(dest, exist_ok=True)
        with open(os.path.join(dest, "AFCGMode.asd"), "wb") as f:
            f.write(data)
        with open(replay_src, "rb") as f:
            replay_data = f.read()
        if len(replay_data) < 8 or replay_data[:4] != b"GD\x01\x01":
            raise ValueError(f"回想解锁记录格式错误: {replay_src}")
        replay_dest = os.path.join(dst_dir, "UnlockData", "Collection.asd")
        shutil.copy2(replay_src, replay_dest)
    print("  [解锁] UnlockData/AFCGMode.asd（仅合并 CG，不覆盖游戏进度）")
    print("  [解锁] UnlockData/Collection.asd（首次回想读取时备份原记录并启用完整条目）")
    return len(data) + os.path.getsize(replay_src)

def main():
    dry_run = "--dry-run" in sys.argv
    os.makedirs(DST_DIR, exist_ok=True)
    total_bytes = 0

    print(f"源目录: {SRC_DIR}")
    print(f"目标目录: {DST_DIR} ({'仅预览' if dry_run else '执行复制'})\n")

    for fn in REQUIRED_FILES:
        src = os.path.join(SRC_DIR, fn)
        dst = os.path.join(DST_DIR, fn)
        if not os.path.exists(src):
            print(f"[警告] 缺少文件: {fn}")
            continue
        size = os.path.getsize(src)
        total_bytes += size
        print(f"  [文件] {fn:<24} {size / (1024*1024):8.2f} MB")
        if not dry_run:
            shutil.copy2(src, dst)

    for dn in REQUIRED_DIRS:
        src = os.path.join(SRC_DIR, dn)
        dst = os.path.join(DST_DIR, dn)
        if not os.path.isdir(src):
            print(f"[警告] 缺少目录: {dn}")
            continue
        dir_size = sum(
            os.path.getsize(os.path.join(r, f))
            for r, _, fs in os.walk(src) for f in fs
        )
        total_bytes += dir_size
        print(f"  [目录] {dn + '/':<24} {dir_size / (1024*1024):8.2f} MB")
        if not dry_run:
            if os.path.exists(dst):
                shutil.rmtree(dst)
            shutil.copytree(src, dst)

    total_bytes += copy_cg_unlock(SRC_DIR, DST_DIR, dry_run)

    # 写入 xsystem4 配置文件（指定中文 GBK 编码与字体）
    ini_path = os.path.join(DST_DIR, "xsystem4.ini")
    ini_content = (
        "; xsystem4 iPad 配置文件\n"
        "encoding = gbk\n"
        "font-mincho = fonts/NotoSansCJK-Regular.ttc\n"
        "font-gothic = fonts/NotoSansCJK-Regular.ttc\n"
        "joypad = true\n"
        "no-antialias = false\n"
    )
    if not dry_run:
        with open(ini_path, "w", encoding="utf-8") as f:
            f.write(ini_content)
        os.makedirs(os.path.join(DST_DIR, "SaveData"), exist_ok=True)

    print(f"\n最小运行包总计: {total_bytes / (1024*1024*1024):.2f} GB")
    if dry_run:
        print("提示: 去掉 --dry-run 参数即可执行实际复制。")

if __name__ == "__main__":
    main()

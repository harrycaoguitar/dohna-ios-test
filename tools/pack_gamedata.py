"""
将原版目录精简为 iPad 侧载所需的最小运行资源包 (GameData)。
剔除 001.bin/002.bin、.bak 备份、修改器、MOD 备份等冗余文件，体积从 ~9GB 降至 ~3.6GB。
"""
import os
import shutil
import sys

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

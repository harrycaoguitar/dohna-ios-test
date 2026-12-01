# 《多娜多娜》xsystem4 iPad 原生侧载工程实操指南

## 1. 工程目录结构

- `xsystem4/`：已打补丁的开源 System 4 引擎（启用了 `ALLOW_HLL_STUBS` 自动兜底与 iOS arm64 编译目标）
- `ios-port/`：iPadOS 壳工程配置（`Info.plist`、`ios_launcher.m`、`ios-arm64-cross.txt`）
- `.github/workflows/build-ios-ipa.yml`：云端 `macos-14` 自动编译打包未签名 `.ipa` 流水线
- `tools/pack_gamedata.py`：精简游戏资源脚本（剔除 5GB+ 冗余备份，保留 3.36 GB 核心运行文件）
- `tools/audit_ain.py`：`.ain` 字节码 HLL 依赖审计脚本

## 2. 零 Mac 云端生成 `.ipa` 步骤

1. 在 GitHub 创建一个**私有仓库**（Private Repo）。
2. 在本目录 `d:\游戏移植` 初始化并推送代码（`.gitignore` 已自动排除游戏资源包，只会上传纯源码与构建脚本）：
   ```powershell
   cd d:\游戏移植
   git init
   git add .gitignore .github ios-port tools
   # 将已修改的 xsystem4 作为普通源码目录提交（或推送到你的 fork）
   git commit -m "init xsystem4 ipad port"
   git branch -M main
   git remote add origin https://github.com/<你的用户名>/<私有仓库名>.git
   git push -u origin main
   ```
3. 打开 GitHub 仓库 → **Actions** → 选择 **Build xsystem4 iPad IPA (Unsigned)** → 点击 **Run workflow**。
4. 等待约 5–8 分钟编译完成，在页面底部的 **Artifacts** 下载 `xsystem4-ipad-unsigned.ipa`（约 15–25 MB）。

## 3. 精简游戏资源与 iPad 侧载导入

1. 在 Windows 运行精简打包脚本，生成干净的 3.36 GB 游戏目录 `d:\游戏移植\GameData_iPad`：
   ```powershell
   python d:\游戏移植\tools\pack_gamedata.py
   ```
2. 使用 **Sideloadly / AltStore / SideStore / TrollStore** 将 `xsystem4-ipad-unsigned.ipa` 侧载安装到 iPad。
3. 首次打开 **XSystem4 iPad**，App 会自动在沙盒内创建 `GameData` 目录并弹出提示。
4. 通过数据线（Finder / iTunes 文件共享）或 iPad「文件」App，将 `GameData_iPad` 内的全部文件复制到：
   `我的 iPad → XSystem4 iPad → GameData`
5. 重启 App 即可加载 `dohnadohna.ain`。

## 4. 真机调试与迭代（查看 HLL/VM 日志）

- 每次运行后，引擎会将完整标准输出与缺失接口日志写入：
  `我的 iPad → XSystem4 iPad → xsystem4_debug.log`
- 若启动后停在某个界面或报错，直接把 `xsystem4_debug.log` 里的 `[HLL-STUB]` 或 VM 错误信息发回来，即可按实际调用链路精准补齐对应的 `PartsEngine` / `SealEngine` / AIN v14 VM 指令。

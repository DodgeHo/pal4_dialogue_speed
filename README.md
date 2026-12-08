# PAL4 对白加速

**中文** | [English](README.en.md)

给 [PAL4Plus](https://gitee.com/betesla/pal4_inject) 宿主用的原生 MOD，加速《仙剑奇侠传四》的对白打字。
一个开关，没有滑条。

- **开** —— 对白以约 4 倍速输出，中英文文本都生效。
- **关** —— 恢复原版节奏，逐字节还原。

不改磁盘上的任何文件。补丁在运行时写入 `OIRAMLOOK.dll` 的内存，关掉开关时撤销。

> 英文说明见 [README.en.md](README.en.md) · For English, see [README.en.md](README.en.md)

## 为什么需要它

英化包（English translation pack）自带一个已改过的 `OIRAMLOOK.dll`，把对白固定成 4 倍速。
如果你只玩翻译版，这没问题。本 MOD 做的是**同一件事，但在运行时对任意版本生效**，包括中文原版，
并且可以随时开关。

## 原版对白是怎么出字的

PAL4 在 `OIRAMLOOK.dll` 里逐字显示对白，受两个条件同时约束：

1. **计数器**（`[esi+0x108]`）—— 每帧加几个字；
2. **时间闸** —— 每字符 `0.1f` 秒的延迟，外加一个浮点比较，判断"这一帧到时间了没"。

英化包把两者都拆了。本 MOD 也是。

## 修改说明

偏移均为 `OIRAMLOOK.dll` 的 RVA（映像基址 `0x10000000`）。该 DLL 的 `.text` 段
`VA == 文件偏移`，所以同一组数字也可以直接当文件偏移用。

### 1. 计数器 · 主路径 —— RVA `0xB127`，13 字节

```
原版   8b 86 08 01 00 00 40 89 86 08 01 00 00
       mov  eax, [esi+0x108]
       inc  eax
       mov  [esi+0x108], eax

改后   83 86 08 01 00 00 04 90 90 90 90 90 90
       add  dword ptr [esi+0x108], 4
       nop ×6
```

### 2. 计数器 · 分支路径 —— RVA `0xB154`，7 字节

```
原版   40 89 86 08 01 00 00
       inc eax
       mov [esi+0x108], eax

改后   83 86 08 01 00 00 04
       add dword ptr [esi+0x108], 4
```

### 3. 每字符延迟 —— RVA `0xB8902`，4 字节

```
原版   cd cc cc 3d     float 0.1f    ; 每字符 100 毫秒
改后   00 00 00 00     float 0.0f
```

### 4. 时间闸 —— RVA `0xB8ACE`，15 字节

```
原版   d8 9e 78 08 00 00   fcomp dword ptr [esi+0x878]
       df e0               fnstsw ax
       25 00 41 00 00      and eax, 0x4100
       75 21               jnz +0x21           ; 时间没到，跳过

改后   dd d8               fstp st(0)          ; 丢弃比较结果
       90 ×13              nop
```

### 最容易踩的坑

**只改第 1、2 处，中文文本看不出任何变化。**

计数器虽然写着"每帧加 4 个字"，但 `0xB8ACE` 的时间闸还在决定这一帧到底推不推进，
`0xB8902` 也还在强制每字符 100 毫秒的间隔。结果就是中文照旧一个字一个字蹦，
计数器的修改完全被抵消。

**真正解除限制的是第 3、4 处，两处缺一不可。** 第 1、2 处再负责定节奏。

一个验证办法：把英化包的 `OIRAMLOOK.dll` 和原版逐字节比对，差异正好落在这 4 个位置
（因为第 1、2 处中间有 4 个字节 `08 01 00 00` 没变，比对结果会显示成 6 段区间，
实际是 4 个逻辑修改点）。

## 安全机制

本 MOD 认不出来的东西，一律不写。

- **写前校验** —— 每处都与上面的原字节比对；同时接受"已经改过"的形态，所以叠在英化包上跑不会二次写入。
- **不匹配就跳过** —— 版本不符时整份放弃，把实际读到的字节打进 `mods\mod_host.log`，不猜。
- **写后回读** —— 写完立刻读回比对，校验失败会报错，而不是当作成功。
- **关闭即还原** —— 打开开关前会保存原字节，关掉时逐字节写回，不用重启。

## 已知取舍

第 3、4 处改成固定值后，速度**不再可调**——时间闸被彻底移除，节奏只由计数器的常量决定。
所以面板做成一个开关而不是滑条。想换档位，改源码里的 `kStep` 重新编译。

## 构建

需要 MSVC x86 工具链。

```bat
build.bat
```

输出 `build\bin\dialogue_speed.dll`。脚本用 `vswhere` 自动定位 Visual Studio，
也可以直接在 Developer Command Prompt 里跑。

`include/pal4mods/host.h` 取自 PAL4Plus 作者 SDK（MIT），仓库因此可以独立编译，
不需要额外下载。

## 打包

原生 MOD 必须签名。

```powershell
python p4mod.py pack mod.json --files payload --private-key author.p4key --output dialogue_speed.p4mod.zip
python p4mod.py inspect dialogue_speed.p4mod.zip
```

`payload` 目录里要放 `bin\dialogue_speed.dll`。**私钥不要进仓库**，每次发版沿用同一把——
换密钥会强制玩家重新确认作者公钥。

## 安装与测试

```
PAL4Mods → MOD 管理 → 导入 ZIP
```

首次导入确认作者公钥，启用 MOD，从游戏原入口启动。进任意对白场景后，在 MOD 面板里
切换 **Enable faster dialogue**，立即生效，无需重启。

在 `mods\mod_host.log` 里看到 `dialogue_speed: patched OIRAMLOOK.dll (4 sites)` 即表示补丁已落地。

## 兼容性

| 项目 | 值 |
| --- | --- |
| 游戏版本 | PAL4 RW 1.1（`pal4_rw_11`） |
| 宿主 ABI | `pal4_mod_register_v1`，ABI v1 |
| 冲突声明 | 无 |

只验证过 RW 1.1 的 `OIRAMLOOK.dll` 布局。其它版本会被识别并跳过，不会盲目写入。

## 许可证

MIT，见 [LICENSE](LICENSE)。

`include/pal4mods/host.h` 来自 PAL4Plus 作者 SDK，同样为 MIT。

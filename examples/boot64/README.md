# boot64 — 用 tatum 汇编的 x86-64 两阶段引导程序

一个完整的最小引导链：BIOS 加载 512 字节引导扇区 → 读入 Stage2 →
实模式 → 32 位保护模式 → 64 位长模式 → VGA 文本 shell。
全部由 `tatum -f bin` 汇编，**不依赖 NASM、不链接、无外部库**。

## 文件

| 文件 | 说明 |
| --- | --- |
| `stage1.asm` | 512 字节引导扇区（`org 0x7C00`）。用 BIOS `INT 13h AH=02h` 逐 CHS 扇区把 Stage2 读到 `0x0800:0000`，远跳转过去 |
| `stage2.asm` | `org 0x8000`。检查 CPUID long mode → 建 GDT → 进保护模式 → 建 2 MiB 大页页表（`0x9000`/`0xA000`/`0xB000`）→ 开 PAE/LME/PG → 进长模式 → VGA shell |
| `build.py` | 汇编两段并拼成 1.44 MiB 软盘镜像 `boot64.img` |
| `bochsrc` | bochs 3.1 配置（BIOS/VGA ROM 路径按本机安装位置） |
| `run_bochs.py` | 启动 bochs；`--verify` 无界面自检 `S2PLH` |

## 构建与运行

```sh
cd examples/boot64
python build.py                  # 生成 stage1.bin / stage2.bin / boot64.img
python run_bochs.py --verify      # 无界面自检，应打印 S2PLH / PASS
python run_bochs.py              # 打开 bochs 窗口
```

`build.py` 自动查找 `tatum.exe`（`../../build/bin/{Release,Debug}/`、
`TATUM` 环境变量、`--tatum` 参数或 PATH）。bochs 查找 `BOCHS` 环境变量、
常见安装路径或 `--bochs` 参数。

## Shell 命令

进长模式后屏幕显示 banner 与 `tatum> ` 提示符。支持：

```
help     帮助      clear    清屏
echo ... 回显文本   ver      版本
about    关于      halt     停机
reboot   重启（键盘控制器 0x64 端口 0xFE）
```

行编辑支持可打印字符、退格、回车；键盘用 PS/2 轮询（端口 `0x64`/`0x60`），
扫描码集 1 简化映射为 ASCII。

## 验证标记

引导程序在每个阶段往 `0xE9` 写一个字符，bochs 的
`port_e9_hack: enabled=1` 会把它们输出到终端：

| 标记 | 阶段 |
| --- | --- |
| `S` | Stage1 引导扇区开始执行 |
| `2` | Stage2 入口（实模式） |
| `P` | 32 位保护模式 |
| `L` | 64 位长模式 |
| `H` | shell 就绪 |

看到 `S2PLH` 即证明三阶段切换全部走通。串口 `0x3F8` 同时写到
`serial.out` 作备用调试通道。

## 实现要点与坑

- **BIOS 不支持扩展读**：本机 bochs 3.1 的 BIOS 返回
  `int13_diskette: unsupported AH=42`，所以 Stage1 用传统 CHS `AH=02h`
  逐扇区读，不能改用 LBA。
- **`org` 与页表对齐**：`align 4096` 只对齐文件偏移。用 `org 0x8000`
  时 `align 4096` 得到的线性地址 `0x9000`/`0xA000`/`0xB000` 恰好
  4 KiB 对齐；改成 `org 0x7E00` 会得到 `0x8E00`（错位），CR3 会拒绝。
- **tatum 方言的大小前缀**：`mov [mem], imm` 必须写 `mov byte/word [mem], imm`；
  `mov [mem], reg` 从寄存器推断尺寸，不能加前缀；`mov seg, imm` 不合法，
  要经通用寄存器中转。
- **远跳转编码**：`jmp 0x08:label` 在 16 位段编出 `EA offset16 seg16`，
  在 32 位段编出 `EA offset32 seg16`，都可用于模式切换。
- **串口写前等 THR**：直接连续 `out 0x3F8, al` 会触发 bochs 的
  `write to tx hold register when not empty`；`0xE9` 无此问题，故验证标记
  走 E9。
- **win32 GUI 不能配 SDL keymap**：原来 `keyboard: keymap=.../sdl-pc-us.map`
  在 `display_library: win32` 下启动即 panic
  `Keymap file not designed for this display library`（nogui 不检查，
  所以 `--verify` 照样 PASS）。win32 显示库自己把按键转成扫描码，
  bochsrc 里不要写 `keyboard: keymap=` 行。
- **CRT 换行只认 CR**：字符串里的 `13,10` 中 LF(10) 若当字符写屏会显示
  怪符号；`putc` 必须忽略 LF、只用 CR 触发换行。Stage2 入口还用
  `int 10h AH=00 AL=03` 强制 80x25 文本模式，避免 BIOS 留下图形模式。
- **写屏前先存字符**：`putc` 用 `RAX` 算 `(vrow*80+vcol)*2` 会把入口的
  `AL`（待显示字符）冲掉，写进显存的是地址低字节，屏幕出现整屏 CP437
  怪符号（0x02→☺、0x03→♥…）。必须先 `movzx rcx, al`，最后 `mov [rdx], cl`。
  同理 `getc` 的 keymap 用 `[rbx+disp32]`，disp32 要指向 `keymap` 线性地址。
- **光标本机不动**：直接写 `0xB8000` 只改字符，不动 VGA CRTC 光标寄存器。
  每次改行列后要往 `0x3D4/0x3D5` 写索引 `0x0F`/`0x0E`（位置低/高字节，
  位置 = `vrow*80+vcol`），否则光标钉在左上角。清屏同样要重置光标。

## 验证状态

- 静态：`tatum -f bin` 两段汇编零错误；Stage1 恰好 512 字节、`55 AA` 签名；
  `--disasm` 逐段核对 16/32/64 位指令流（含 GDT/CR0/CR4/EFER/CR3 与
  远跳转）编码正确。
- bochs：BIOS 成功跳到 `0000:7C00`，Stage1 完成读盘与远跳转（观察到
  `CS=0x0800`），无 triple fault / panic。
- 自动化逐标记回执：`python run_bochs.py --verify` 用
  `display_library: nogui` 启动 bochs，`port_e9_hack` 把阶段标记直接打到
  stdout，断言 `S2PLH` 后打印 PASS；已实测通过，证明 Stage1 读盘、三阶段
  模式切换与 shell 入口全部走通。GUI 窗口再目视确认屏幕内容与键盘命令。

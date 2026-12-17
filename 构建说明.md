# 零落地版 · 编译前源码与构建说明

## 文件清单

| 文件 | 作用 |
|---|---|
| `零落地版启动器.c` | 启动器全部源码（约 280 行，纯 Win32 API + Winsock2，无第三方库） |
| `追加载荷.py` | 把 HTML 追加到 exe 尾部，生成 12 字节尾部索引 |
| `构建零落地版.sh` | Linux 下一键交叉编译 + 追加 |
| `构建说明.md` | 本文件 |

HTML 本体（`点名表优化版.html`）未包含在此目录，构建时通过 `HTML=` 指定路径。

## 一、Linux 交叉编译（本环境使用的方式）

```bash
sudo apt install gcc-mingw-w64-i686 mingw-w64-i686-dev
cd 零落地版源码
HTML=/data/inputs/点名表优化版.html ./构建零落地版.sh
```

等价的手工命令：

```bash
i686-w64-mingw32-gcc -Os -s -mwindows -static -fno-ident \
    -I/usr/share/mingw-w64/include \
    零落地版启动器.c -o 启动器.exe \
    -lws2_32 -lshell32 -luser32 -lgdi32

python3 追加载荷.py 启动器.exe 点名表优化版.html 机电班级随机点名系统_零落地版.exe
```

参数含义：`-Os` 体积优先、`-s` 去符号、`-mwindows` GUI 子系统（不弹控制台）、
`-static` 静态 CRT、`-fno-ident` 去掉编译器标识。产出约 19 KB 的 32 位 PE。

## 二、Windows 上原生编译（MinGW-w64 / TDM-GCC）

装好 i686 版 MinGW-w64 后，在 CMD 里：

```bat
gcc -Os -s -mwindows -static 零落地版启动器.c -o 启动器.exe -lws2_32 -lshell32 -luser32 -lgdi32
python 追加载荷.py 启动器.exe 点名表优化版.html 机电班级随机点名系统_零落地版.exe
```

没有 Python 时，用 PowerShell 完成追加：

```powershell
$exe  = [IO.File]::ReadAllBytes('启动器.exe')
$html = [IO.File]::ReadAllBytes('点名表优化版.html')
$magic= [Text.Encoding]::ASCII.GetBytes('DMHTMv01')
$len  = [BitConverter]::GetBytes([uint32]$html.Length)
[IO.File]::WriteAllBytes('机电班级随机点名系统_零落地版.exe', $exe + $html + $magic + $len)
```

## 三、exe 二进制布局

```
[19,456 B 启动器 PE][44,249 B 原版 HTML][8 B 'DMHTMv01'][4 B 小端长度]
```

`load_payload()` 用 `GetModuleFileNameW` 拿到自身路径、`CreateFileW` 只读打开，
`SetFilePointer(FILE_END, -12)` 读尾部索引，验魔数后按长度把 HTML 读进内存。
PE 加载器不理会节区之外的 overlay 数据，因此 exe 仍可正常执行。

**注意**：编译完的 `启动器.exe` 直接运行会报"程序文件不完整"，必须追加 HTML 载荷。

## 四、改动入口

| 想改什么 | 改哪里 |
|---|---|
| 端口 | `BASE_PORT`（默认 47821，占用顺延 20 个） |
| 浏览器查找路径 | `launch_browser()` 里的 `vars[]` / `rests[]` |
| 托盘文案 / 图标 | `tray_loop()`、`wnd_proc()` |
| 换页面内容 | 重新执行「追加载荷」步骤即可，**不用重编译 C 源码** |
| HTTP 响应头 | `serve_one()` 里的 `hdr` 模板 |

## 五、依赖与限制

- 导入表：`KERNEL32.dll`、`msvcrt.dll`、`SHELL32.dll`、`USER32.dll`、`WS2_32.dll`，均为 Win7 自带。
- 目标机需有 Chromium 内核浏览器（Chrome 109 / Edge 109 / 360 / QQ 等）；只有 IE 时页面 CSS 与 `fetch` 会失效，程序会弹警告。
- 只监听 `127.0.0.1`，不写文件、不写注册表、不装服务。
- 未在 Win7 实机启动验证过（构建环境为 Linux），首次请在目标机器上试运行。

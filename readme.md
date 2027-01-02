# <img src="img/macos-icon.png" width="48" height="48" align="absmiddle" alt=""> L4D2 IPv6 联机助手

这是基于 [ll2594/L4D2IPV6ConnectHelper](https://github.com/ll2594/L4D2IPV6ConnectHelper) 开发的 Windows、macOS 和 FreeBSD 版本。游戏只需连接本地 IPv4 端口，助手通过 UDP 把数据转发到 IPv6 服务器，再把回复送回游戏。

| 平台 | 界面 | 已验证环境 |
| --- | --- | --- |
| Windows | Win32 系统控件，无需 Qt | Windows 11 x64，Debug 和 Release，非交互会话 |
| macOS | AppKit | Apple Silicon |
| FreeBSD | Qt 6 Widgets | FreeBSD 15.1 amd64，Qt 6.11.3，KWin Wayland 虚拟显示 |

三个平台均通过了原生编译、双向 UDP 回环和界面自动化测试。尚未进行游戏内联机测试。

## 联机

![macOS 联机助手窗口](img/macos.png)

1. 在运行游戏的电脑上打开助手，填入服务器域名或 IPv6 地址。支持 `::1` 或 `[::1]` 这样的地址格式，端口单独填写。
2. 把远程端口改为服务器提供的 UDP 端口。首次使用时，远程端口为 `50721`，本地端口为 `33233`，本地 IPv6 为「自动」。助手会自动选择本地 IPv4 地址。
3. 点击「启动转发」。看到「转发中」后点击「复制」，将指令粘贴到游戏开发者控制台运行。例如，本机 IPv4 为 `192.168.1.20` 时，指令为 `connect 192.168.1.20:33233`。请使用自己窗口里的指令。
4. 游戏期间保持助手运行。要更换服务器或端口，先点击「停止转发」。

每次成功启动转发后，助手会在当前用户的本机设置里记住域名、远程端口和本地端口，下次打开自动填入。启动失败不会覆盖上次的设置。直接使用 IPv6 地址启动时只记住端口，并清除上次保存的域名。助手不保存解析出的 IP 地址或手动选择的网卡。

底部「转发中」默认只显示域名和端口。双击域名可查看当前转发使用的 IPv6 地址，再双击一次就会隐藏。每次启动转发都会恢复隐藏状态。直接输入 IPv6 时，底部会显示「已隐藏」，上方输入框仍会保留原地址。

「转发中」表示本地转发器已经启动。实际联机还需要本机能通过 IPv6 访问服务器，并且服务端能在指定端口接收 UDP。如果域名只有 IPv4 记录，请向服主索取 IPv6 地址。若本地 IPv4 端口被占用，改用其他空闲端口并重新复制指令。

macOS 和 FreeBSD 启动时按系统路由选中当前联网网卡的 IPv4 地址。使用 VPN 或多张网卡时可以手动切换。

Windows 每次启动都会从已启用的网卡中选择本地 IPv4。优先顺序为 `192.168.x.x`、`10.x.x.x`、`172.16.x.x` 至 `172.31.x.x`、其他可用的单播地址。同一优先级有多个地址时，优先选系统路由使用的地址，否则选网卡列表中的第一个。没有默认路由也可以选中局域网地址。

找不到可用地址时会回退到 `127.0.0.1`。也可以手动选它来限制 IPv4 端口仅供本机访问。若游戏连接回环地址超时，请改选实际联网的网卡并重新复制指令。

监听网卡地址时，网络中的其他设备也可能向该端口发包。macOS 和 FreeBSD 使用系统分配的 IPv6 源端口，回包发给最近发包的 IPv4 客户端。

### Windows 转发行为

Windows 版沿用 [原版的 UDP 转发逻辑](https://github.com/ll2594/L4D2IPV6ConnectHelper/blob/1.0/UdpForwarder_lib/src/UdpForwarder.cpp)。默认本地 IPv4 端口为 `33233`，可以手动修改。

- 本地 IPv6 绑定与服务器相同的 UDP 端口。例如远程端口为 `27016` 时，本机也要能绑定相应 IPv6 地址的 `27016`。如果绑定失败，请释放该端口或选择其他可用的本地 IPv6 地址。修改本地 IPv4 端口无法解决这个冲突。
- 助手将收到的 IPv4 数据报原样转发给服务器。首个发包的 IPv4 地址和端口决定回包去向，直到停止转发。游戏重启或换端口后，请停止再启动转发。
- 与原版一样，IPv6 套接字接收来自任意地址和端口的数据报。首个 IPv4 客户端确定后，收到的 IPv6 数据报都会转给它。请选择可信网络，按需限制入站流量。

## 从源码构建

在源码根目录运行以下命令。Windows 使用 Winsock，macOS 和 FreeBSD 共用另一套 C++17 转发实现。

### Windows（x64）

将 CMake、Ninja 和 [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases) 的 x64 UCRT 工具加入当前 PowerShell 会话的 `PATH`，然后运行以下命令。玩家只需运行生成的 `L4D2Helper.exe`。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_COMPILER=clang++.exe" "-DCMAKE_RC_COMPILER=windres.exe"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
.\build\native\L4D2Helper.exe
```

如需调试，使用单独的构建目录，配置时将 `Release` 改为 `Debug`。原项目的 Qt 5 源码仍保留，可在安装了相应依赖的环境中用 `-DL4D2_LEGACY_QT5=ON` 单独构建。

#### 排查游戏连接超时

Windows 版只生成一条 `connect` 指令。手动选择 `127.0.0.1` 并使用默认本地端口时，指令为 `connect 127.0.0.1:33233`。

Windows 构建时可在第一条 CMake 命令中加入 `-DL4D2_DIAGNOSTICS=ON`。诊断版在窗口底部显示本次转发的四个 UDP 包计数和最近一次 Winsock 错误码。统计不记录包内容，停止转发后清零。

在游戏中执行窗口里的 `connect` 指令，等一次连接尝试结束，再对照计数。

| 观察结果 | 下一步 |
| --- | --- |
| 助手收到的 IPv4 包一直为零 | 核对指令中的地址和端口，确认当前助手正在监听。可改用网卡 IPv4 后重新启动转发并复制新指令，比较两次计数。 |
| 已发往服务器，但没有 IPv6 回包 | 核对服务器域名、远程 UDP 端口和 IPv6 连通性。发送成功只说明本机接受了数据。 |
| 已收到服务器回包，但回传游戏的计数一直为零 | 在停止转发前记下错误码。 |
| 四项都在增长 | 双向转发已有流量。若仍无法进服，请结合游戏控制台提示继续排查。 |

### macOS（仅 Apple Silicon）

需要 Xcode Command Line Tools 和 CMake。装有 Homebrew 时可用 `brew install cmake` 安装 CMake。GUI 无需 Qt。

使用完整的 Xcode 27 或更新版本时，构建会编译 [Icon Composer 分层图标](native/macos/L4D2Helper.icon)，支持默认、深色、透明和着色外观。仅安装命令行工具或使用旧版 Xcode 时，会使用随源码提供的 [ICNS 图标](native/icons/L4D2Helper.icns)。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build --parallel
open build/native/L4D2Helper.app
```

### FreeBSD

在 FreeBSD 桌面机上安装依赖。以下 `pkg` 命令需要管理员权限。

```sh
pkg install cmake qt6-base
```

用普通用户构建、运行。安装到用户目录后，确保 `$HOME/.local/bin` 在桌面会话的 `PATH` 中，便可从应用菜单启动。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/native/l4d2-helper
cmake --install build --prefix "$HOME/.local"
```

### macOS 和 FreeBSD 测试

```sh
(cd build && ctest --output-on-failure)
```

macOS 和 FreeBSD 的转发测试会临时占用 `127.0.0.1:33233`，界面测试使用 `43233` 至 `43235`。请先确认这些回环端口空闲。测试需要 IPv4 和 IPv6 回环，macOS 的界面测试还需要已登录的桌面会话。使用 `-DBUILD_TESTING=OFF` 可以只构建应用和命令行工具。

## 服主工具

如果服务器已经提供 IPv6 UDP 端口，玩家无需运行本节命令。只有 IPv4 游戏服务的服主可以在双栈服务器上安装 `socat`，用随附的命令生成器列出转发命令。例如将服务器 IPv6 端口 `50721` 转发至本机 IPv4 端口 `27015`，请将示例域名替换成解析到该机 IPv6 地址的域名。

```sh
./build/native/socatCmdGenerator server.example.org 50721 27015
```

生成器只打印候选命令。选择游戏服务实际监听的 IPv4 地址对应的那一行，在服务器上运行。

## English

The status line shows the server name and port by default. Double-click the name to reveal the current IPv6 address and double-click again to hide it. Each new session starts with the address hidden. If you enter an IPv6 literal, it remains visible in the input field.

This port lets Left 4 Dead 2 reach IPv6 UDP servers through an IPv4 listener. macOS and FreeBSD select the IPv4 address used by the system route. Windows prefers `192.168.0.0/16`, then `10.0.0.0/8`, then `172.16.0.0/12`, then other usable unicast addresses. The system route breaks ties within each group on Windows. You can select `127.0.0.1` manually for local-only access. Enter the server name and UDP port, start forwarding, and copy the generated command into the game console. Keep the helper running while playing.

The first launch uses local port `33233` and remote port `50721`. Each successful start saves the hostname and both ports for the next launch. Using an IPv6 literal clears the saved hostname and keeps only the ports.

The Windows client uses native Win32 controls and Winsock. It binds the local IPv6 socket to the server's UDP port and forwards incoming IPv6 datagrams from any sender to the first IPv4 client. Stop and restart forwarding if the game's source port changes. The macOS client uses AppKit on Apple Silicon, and the FreeBSD client uses Qt 6 Widgets. See the CMake commands above for each platform.

## 致谢

感谢 [ll2594](https://github.com/ll2594) 开发并分享 [L4D2IPV6ConnectHelper](https://github.com/ll2594/L4D2IPV6ConnectHelper)。本分支沿用了原项目的 IPv4 与 IPv6 双向 UDP 转发方案和服务端 `socat` 命令生成工具的设计。

也感谢原项目提到的贴吧用户 [🤤🤤🤤](https://tieba.baidu.com/home/main?id=tb.1.e1fbdec0.HIZFbFNTZqjjjUdjvUI30w%3Ft%3D1647573978) 分享[转发思路](https://tieba.baidu.com/p/8215288821)。

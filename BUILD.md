# 开发、构建和验证

在 Linux x86-64 主机上以普通用户构建。下列包名面向 Ubuntu 24.04。源码目录与交叉工具链路径请避免空格。仓库不包含预编译依赖，首次运行需要网络和足够的磁盘空间。

## 桌面模拟

```sh
sudo apt-get install build-essential pkg-config cmake ninja-build curl \
  libcurl4-openssl-dev libssl-dev libsdl2-dev libfreetype6-dev zlib1g-dev \
  python3-venv nodejs npm mpv openssl git ffmpeg
python3 -m venv build/venv
. build/venv/bin/activate
python3 -m pip install -r tests/requirements.txt
tools/build.sh host
python3 tests/fixture.py build/desktop-host/q2-netease --demo
```

桌面版在 SDL 窗口里绘制与设备相同的 375 × 320 画面。鼠标可模拟触摸，上下键或滚轮移动，Enter 是中键，Esc 返回，空格控制播放，左右键切歌。搜索框也接受系统输入法。模拟服务只监听本机 HTTPS，生成临时证书、密钥、虚构歌单和合成音频。屏幕中的示例二维码会自动变成已授权，不用拿手机扫。

```sh
tools/test.sh host
tools/build.sh sanitize
tools/test.sh sanitize
```

测试版的 `--headless` 和 `--fixture` 在发布构建中关闭。模拟地址仅允许 HTTPS 回环地址。桌面无界面测试会将解码音频发送至测试输出，打包验证另行检查真实 PCM 样本。

## 交互原型与画面检查

桌面构建会准备拼音表和许可证。在根目录执行下列命令，即可将原型打成一个离线 HTML 文件。

```sh
python3 tools/prototype.py
```

用浏览器打开 `dist/q2-netease-v0.4.3-preview.html`。在路径后加上 `#playing`、`#lyrics` 或 `#details` 可直接查看三个播放画面。原型不依赖网络，所有图像、键盘数据和合成器都包含在文件里。用触控或鼠标拖动模拟滑动。

原型的可选自动化测试需要本机 Chromium 和 playwright-core，测试期间页面处于离线状态。可通过 `CHROMIUM_PATH` 指定浏览器路径。

```sh
npm install --prefix build/ui-test --ignore-scripts --no-save playwright-core@1.60.0
NODE_PATH="$PWD/build/ui-test/node_modules" node tests/prototype.cjs
```

`tools/test.sh host` 和 `tools/test.sh mips` 包括图形测试。它检查极端封面亮度、边缘平滑、背景复用和整幅封面的像素，记录更换背景与绘制详情页样本的耗时。样本只覆盖绘制，不含下载、解码和屏幕传输。设备发行包测试把可复查的帧缓冲截图放在 `build/screens/card`。

## Q2 交叉构建

保持两个项目平级，或把 `Q2_POD` 设为已有 [Q2 Pod](https://github.com/DiamondBond/q2-pod) 源码的绝对路径。依赖该项目的 `tools/thirdparty.py` 和 `tools/check_app.py`，参考提交 `81d36c42d348`。无需山灵固件 ZIP。构建助手在本项目的 `build/cross` 里单独启用 C++，不改固件源码和它的编译缓存。

```sh
sudo apt-get install gcc-multilib g++-multilib gperf bison flex help2man \
  libtool-bin texinfo automake autoconf gawk patch gettext libncurses-dev \
  unzip zip wget rsync bzip2 xz-utils perl file bc python3-dev \
  qemu-user qemu-system-mips e2fsprogs
export Q2_POD="$(cd ../q2-pod && pwd)"
export JOBS=8 Q2_THIRDPARTY_JOBS=8
tools/build.sh mips
tools/test.sh mips
tools/build.sh release
tools/test.sh release
(cd dist && sha256sum -c q2-netease-v0.4.3.zip.sha256)
```

建议使用支持 npm 锁文件第三版的 npm 和受维护的主机 Node.js。构建目标固定为 MIPS32r2 小端、o32、硬浮点、FP64、NaN 2008、glibc 2.28。主机多架构 C++ 库供 V8 构建工具使用。完整构建会编译编译器、音频库、mpv 和 Node.js，请避免同时运行两次交叉构建。只改应用 C++ 且依赖已经备好时，使用以下命令快速迭代。

```sh
cmake --build build/release --parallel 8
python3 tools/package.py
tools/test.sh release
```

发布包为 `dist/q2-netease-v0.4.3.zip`。脚本只复制指定的发布文件，核对 ELF ABI、动态库、运行路径、npm 锁定版本和卡目录格式。测试解压到临时目录，校验 SHA-256、官方 CLI 和播放器版本，用临时 RSA 密钥检验首次配置及未登录状态，再启动未插桩的应用、音频适配器和 mpv。测试所需的屏幕、按键、DAC、ALSA 和云端账号响应由测试环境提供。`tests/card.py` 检查直接启动的界面，`tests/background.py` 检查正式入口的后台服务、全屏子进程、播放接管和恢复。两者共用 Q2 临时文件名，按顺序运行。

## 整机模拟

```sh
tests/vm/run.sh
Q2_VM_RESERVE_MIB=48 Q2_VM_CLI_CHECKS=2 tests/vm/run.sh
```

先构建 release。虚拟机脚本从交叉工具链缓存读取固定的 Linux 5.10.258 源码，用小型内核、BusyBox 和临时 ext2 文件系统启动 QEMU Malta P5600。内存 128 MiB，无交换分区，无网络。播放器进程以用户 1000 运行。`Q2_VM_RESERVE_MIB` 可保留 0 至 64 MiB 不可交换的匿名内存，模拟固件后台负载。`Q2_VM_CLI_CHECKS` 可同时启动 1 至 3 个官方 CLI 登录状态查询，用来观察多进程的内存占用。并发测试先单独运行一次登录检查，完成本机设备记录初始化。该测试不连接账号，也不复现实际网络延迟。脚本检查官方 CLI 配置和未登录查询、模拟账号的主页、返回系统后的 PCM 输出、后台暂停、继续和退出清理。官方查询使用临时凭据，测试曲目是本机生成的音频。模拟环境与山灵 SoC、内核、音频设备、存储卡及固件后台服务仍有区别。

## 系统音乐源与全屏界面

`q2app` 通过 `row=streaming` 和 `game=1` 将流媒体条目直接交给全屏启动器。`wifi=1` 使固件联网时执行 `run`，启动同一程序的 `--source` 模式。服务独占进程锁，在 `/tmp/q2-netease` 发布 PID。待命时不打开屏幕、不启动 CLI，也不保持 Wi-Fi。

全屏子进程由固件设置 `Q2_POPUP`，连接 `.screen.sock`。如果服务还未就绪，显示可返回的等待页并重试。子进程释放输入和屏幕后才发送就绪字节。服务收到后打开帧缓冲、处理触控并初始化应用，连接断开后恢复帧缓冲和背光。播放和队列始终在服务中。全屏显示或播放会话活动时通过 `.state` 请求 `wifi_hold=1`。

服务通过 `.state` 与 `.state.jpg` 提供播放状态和 JPEG 封面。系统从 `.sock` 发送播放、暂停、上一首、下一首和定位命令。音频线程按 `.out` 打开设备，暂停时先关 PCM 再发布暂停状态。滚轮读取 `/tmp/q2-player` 的音量，使用 `.player` 发送音量请求。固件接管时的等待上限为 1.5 秒。

有相邻的 Q2 Pod 源码和支持位置无关执行的 Python 时，可在发行测试之后运行固件联调。它验证流媒体条目直接全屏启动、断网停止和重连启动，并用固件现有的通用音乐源测试夹具连接实际服务，检查系统首页的按键、待机计时参数和本地播放接管。

```sh
PYTHONPATH="../q2-pod/test/fw:tests${PYTHONPATH:+:$PYTHONPATH}" python3 -m pytest -p conftest -q tests/firmware.py
```

## 代码入口

| 文件 | 职责 |
| --- | --- |
| `packaging/run`、`src/source.cpp` | 服务进程、联网启动、全屏连接、媒体键和状态文件 |
| `packaging/q2app`、`src/main.cpp`、`src/platform.cpp` | 注册流媒体入口，按 `Q2_APP_DIR` 寻址，处理帧缓冲旋转、双缓冲、输入、亮度和退出 |
| `src/app.cpp`、`src/input.cpp`、`src/ui.cpp`、`src/search.cpp` | 页面栈、异步任务、队列、触摸和按键、拼音及英文键盘 |
| `src/draw.cpp`、`src/material.cpp` | 字形、封面、矢量图标、双层高斯模糊和玻璃表面。封面更新时在工作线程生成背景，播放页只在内容变化时绘制 |
| `design/`、`tools/prototype.py`、`tests/prototype.cjs` | 离线交互原型、合成音乐和触摸流程验证 |
| `src/cli.cpp`、`cli/setup.cjs` | 个人开发者通过官方 CLI 配置、授权、搜索、浏览和播放。用独立 HOME 保存本机配置，原始私钥不放入系统命令行 |
| `src/bridge.cpp`、`src/mpv-launch.c`、`src/external.cpp` | 在官方播放器保留原 IPC 的同时，接收控制消息和 PCM，处理暂停、进度、结束、超时及清理 |
| `src/audio.cpp` | 按固件能力请求或归还音频，选择有线、USB 或蓝牙输出，按反馈设置软件增益 |
| `src/service.cpp`、`src/network.cpp`、`src/player.cpp` | 服务分发、厂商接口、HTTPS 请求、封面、重连与 FFmpeg 解码 |
| `tests/fixture.py`、`tests/flow.py`、`tests/personal.py` | 本机 HTTPS 接口、界面流程、CLI 响应替身和真实 mpv 的组合测试，覆盖后台进程复用、播放意外中断和恢复进度 |
| `tests/card.py`、`tests/hardware.c`、`tests/vm/` | 发布 ELF、模拟硬件和受限内存下的系统级测试 |

## 心动模式与播放音质

个人应用沿用官方 CLI。通过 `user favorite` 取得红心歌单编号，使用加密的歌单与歌曲编号调用 `recommend heartbeat`。命令由平台动态下发，可在已登录的同一 CLI 环境运行 `ncm-cli commands` 和 `ncm-cli recommend heartbeat --help` 核实。参数参考[公开调用示例](https://github.com/joeseesun/qiaomu-music-player-ncm/blob/main/SKILL.md)。仅具有设备接口授权时才会直接调用[心动模式接口](https://developer.music.163.com/st/developer/document?docId=6e99f4d7cc68445cbbda72ef0c22b528)，并在播放上报中保留推荐的 `alg` 字段。

随包的 ncm-cli 0.1.7 为 `play` 注册了未列在简短帮助中的 `--bitrate` 参数，接受 128、320、999、1999，默认 128。个人模式把选择保存在 `cliRate`，与设备接口的 `rate` 分开。CLI 不提供已下发音源码率的可靠回执，界面只标注请求值。升级 CLI 后需复核参数。设备授权模式的码率说明见[获取歌曲播放 URL](https://developer.music.163.com/st/developer/document?docId=3d2c9f695ff24f4ea37611614b7f7856)。

## 授权和维护

默认使用 `mode=cli`。有网易云厂商接口授权的设备项目可将 `mode` 改为 `iot`，设置对应的 `appId`、续期所需的 `appSecret`，并在 `device` 对象中提供获分配的 `os`、`model`、`brand`、`channel`、`deviceType`。厂商模式每次启动都要读取其对应的 `private.pem`。该模式支持请求 128、192、320 kbps 或无损源，实际返回音质取决于接口和账号。个人开发者凭据仅适用官方 CLI，详见[平台说明](https://developer.music.163.com/st/developer/document?docId=3b75ab8e475d41ca93d91ebd4dfd383f)。

`tools/downloads.lock` 和 `tools/mpv.lock` 固定上游源代码、字体、证书和数据文件的下载地址及 SHA-256。`tools/node.sh` 固定 Node.js 源码并包含 MIPS 编译调整。`cli/package-lock.json` 由 npm ci 使用。构建不运行第三方 npm 安装脚本。目标机的 Node.js 18 已停止维护，部分间接依赖声明需要更高版本，升级时请重新验证设备兼容性和登录后的动态命令。

应用内 FFmpeg 解码器只编译所需的媒体格式，禁用其网络和文件协议。mpv 使用固件提供的 FFmpeg 共享库。`tools/mpv-fifo.patch` 调整有界 FIFO 写入。用修改后的 LGPL 组件重新链接时，保留上游归属和许可证，替换相应的库源和校验值，重新运行 `tools/media.sh mips` 或在清除对应 Meson 构建缓存后运行 `tools/mpv.sh`，然后重新构建应用和安装包。第三方许可汇总在 `packaging/NOTICE.txt` 和安装包的 `assets/licenses/`。

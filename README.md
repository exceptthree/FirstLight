<p align="center">
  <img src="docs/FirstLight-icon.png" width="80" alt="FirstLight 日出图标">
</p>

<h1 align="center">FirstLight</h1>

<p align="center">Windows 11 x64 登录动画播放器 · 1.0.1</p>

通过 Windows 身份验证后，FirstLight 全屏播放一段本地视频。正常播放时，程序等到末帧显示、音频播完，再淡出到桌面。你可以调整音量、淡出时长和画面比例，也可以只预览，不启用登录播放。

[下载 Windows x64 免安装包](https://github.com/exceptthree/FirstLight/releases/download/v1.0.1/FirstLight-1.0.1-Windows-x64.zip) · [发行说明与校验文件](https://github.com/exceptthree/FirstLight/releases/tag/v1.0.1) · [查看示例动画](media/FirstLight-Optics.mp4) · [从源码构建](#从源码构建) · [首次使用](#首次使用) · [恢复桌面](#恢复桌面)

![FirstLight 主界面，左侧为视频预览，右侧为播放设置和登录开关](docs/FirstLight-1.0.png)

> [!IMPORTANT]
> 启用后，FirstLight 会更改**当前 Windows 账户**的桌面启动入口。请先在本机单显示器环境中试用一次。播放发生在登录成功后，无法替换开机徽标、密码输入页或锁屏解锁画面。部分设备需要先启动资源管理器才能切换桌面，可能短暂露出桌面。

## 示例动画

[**FirstLight / Optical Systems**](media/FirstLight-Optics.mp4) 从系统初始化、访问授权切入光学镜组的分解与合拢。点击下方预览图可打开视频文件页。

[![Optical Systems 动画的四个关键画面](docs/FirstLight-Optics-preview.jpg)](media/FirstLight-Optics.mp4)

| 时长 | 画面 | 视频 | 音频 |
| --- | --- | --- | --- |
| 9.6 秒 | 2560 × 1600，16∶10 | H.264，30 FPS | AAC，48 kHz，立体声 |

仓库和免安装包只收录这一支视频。首次启动时，它会作为默认动画加载。播放自选视频时，请将视频保留在本地固定位置。

## 从源码构建

准备 Windows 11 x64、PowerShell 7、MSYS2 MinGW64 的 `g++` 和 `windres`。在仓库根目录打开 PowerShell 7，依次运行以下命令。构建免安装包可以直接使用仓库中的视频和封面，无需 Python 或 FFmpeg。

```powershell
.\release.ps1
.\tests\release_smoke.ps1
```

工具链默认路径为 `C:\msys64\mingw64\bin`。如果安装在其他位置，给 `release.ps1` 加上 `-CompilerDir` 并传入工具链的 bin 路径。

构建结果位于 `dist/FirstLight-1.0.1-Windows-x64.zip`，旁边的 `.sha256` 文件用于校验。测试会在独立目录解压并检查版本、图标、控件、默认设置与首帧缓存。加上 `-Preview` 会额外播放一次有声全屏预览。测试不会启用真实登录接管。

## 首次使用

1. 下载上方的免安装包或自行构建，将 ZIP 完整解压到本地固定磁盘的可写目录，保留 `runtime` 和 `media` 目录，运行 `FirstLight.exe`。程序未进行代码签名。
2. 拖入本地视频或按 **Ctrl + O** 选择文件。推荐 5 至 15 秒的 H.264 MP4，音频使用 AAC。程序会记住原路径，请保留选中的文件。
3. 按 **F5** 预览并检查画面、音量和淡出时间。单击或按 **Esc** 可跳过。首次启用前需完整预览一次。
4. 选择 **预览并启用一次**，按提示确认。如果已经完整预览过，直接选择 **启用一次**。保存其他工作后注销，再重新登录。
5. 确认动画和桌面均正常后，重新打开 FirstLight，可选择 **开启每次登录播放**。按 **F1** 可查看[应用内帮助](docs/Help-1.0.png)。

## 恢复桌面

正常情况下，打开 FirstLight，点击 **恢复默认登录**，确认状态为 **未启用**。更换视频、调整画面适配、移动安装目录或卸载前，请先完成这一步。

如果登录后没有出现桌面，请按以下顺序操作。

1. 按 **Ctrl + Shift + Esc** 打开任务管理器，选择 **运行新任务**。
2. 浏览到解压目录，运行 `runtime\FirstLight.Recovery.exe`。开发构建的恢复工具在 `bin` 目录。
3. 如果仍没有任务栏，再运行 `explorer.exe`。桌面恢复后，检查应用状态，再决定是否重新试用。

本机设置、按账户隔离的首帧缓存和诊断日志保存在 `userdata` 中。分享日志前，请检查其中的账户名和个人文件路径。更多细节见[使用说明](docs/使用说明.txt)。

## 实现与开发

| 模块 | 用途 |
| --- | --- |
| [设置窗口](src/settings.cpp) | Win32 与 GDI+ 界面、视频选择、预览和启用流程 |
| [会话管理](src/host.cpp) | 协调播放器、资源管理器与桌面交接 |
| [播放器](src/player.cpp) | 核验首帧缓存，预热视频和音频设备，协调播放结束 |
| [渲染](src/renderer.cpp) · [解码](src/media.cpp) · [音频](src/audio.cpp) | Direct3D 11、DXGI、Media Foundation 与 WASAPI |
| [监护](src/guardian.cpp) · [恢复](src/recovery.cpp) | 处理超时、异常退出和恢复默认登录 |

### 开发测试（可选）

开发版的部分测试使用单独的 1600 × 1000 日出短片。请安装 Python 3 和支持 libx264、AAC 的 FFmpeg，并把 FFmpeg 加入 PATH。在仓库根目录运行以下命令生成测试素材。

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install numpy pillow
.\.venv\Scripts\python.exe .\tools\make_demo.py
```

使用 `.\build.ps1 -Clean` 生成开发版。该命令会更新 `bin` 下的可执行文件，先在应用中恢复默认登录。使用 `.\tests\audio.ps1 -Optics` 可对仓库中的光学动画执行静音音频测试。普通使用只需保留解压后的应用文件和选中的视频。

### 重新制作光学动画（可选）

仓库已包含可直接播放的 MP4，构建应用不需要重新渲染。若想修改镜组模型、动效或声音，可在单独的工作副本中运行 [make_optics.ps1](tools/make_optics.ps1)。该脚本使用上一步创建的 Python 虚拟环境，需要 OpenGL 4.3、Microsoft Zira Desktop 英文语音和以下 Python 依赖。它会覆盖该副本中的光学动画，另行生成的伴奏版和小尺寸视频已加入忽略规则。

~~~powershell
.\.venv\Scripts\python.exe -m pip install numpy scipy soundfile opencv-python pycairo fonttools moderngl imageio-ffmpeg
.\tools\make_optics.ps1 -Python .\.venv\Scripts\python.exe
~~~

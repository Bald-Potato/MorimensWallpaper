# MorimensWallpaper

轻量的 Windows x64 交互动态壁纸播放器。使用 C++、Win32 和系统 WebView2，无需 Steam 或 Wallpaper Engine。

**[下载 Windows 免安装版](https://github.com/Bald-Potato/MorimensWallpaper/releases/latest/download/MorimensWallpaper-Windows-x64.zip)** · [查看发行说明和校验值](https://github.com/Bald-Potato/MorimensWallpaper/releases/latest)

| 拉蒙娜动态壁纸 | 塔薇动态壁纸 |
| --- | --- |
| ![拉蒙娜动态壁纸](covers/ramona.png) | ![塔薇动态壁纸](covers/tawi.jpg) |
| 风吹发梢，光点跟随鼠标移动 | 轻移鼠标，拨动流淌的墨色 |

## 使用

1. 解压后运行 `MorimensWallpaper.exe`。首次运行若提示缺少 WebView2，请从[微软官网](https://developer.microsoft.com/microsoft-edge/webview2/)安装 Evergreen Runtime。需要支持 WebGL 的图形环境。
2. 点击「下载」，下载完成后可「预览」或「应用」。两款壁纸分别约 16.1 MiB 和 8.0 MiB。下载后可离线使用。
3. 用「识别」查看屏幕编号。在「显示器」菜单选择播放位置，已应用的壁纸会随之移动。预览窗口会临时替代本程序的桌面播放。
4. 默认关闭主窗口会收起到系统托盘。点击托盘图标重新打开，右键可暂停或退出。「停用」会取消选择，保留下载文件。「退出 Morimens」会结束播放，下次启动时恢复上次选择。
5. 点击「检查新壁纸」同步 GitHub 清单。有更新时可手动下载。清单或下载请求失败时可继续使用本地副本。播放器本身通过 Releases 手动更新。

### 导入自己的 HTML 壁纸

点击「＋ 导入本地」后选择一种方式。

- **单个 HTML 文件**适用于已把图片、脚本、样式全部内嵌的 `.html` 或 `.htm`。
- **壁纸文件夹**适用于包含独立资源的项目。在项目根目录放置 `index.html`、`index.htm` 或唯一的 HTML 入口，资源使用相对路径。建议使用 UTF-8 和专用目录。支持常见 CSS、JS、图片、字体、JSON、音视频以及部分 WebGL 资源。

导入后可预览或应用，修改文件后点击「重载」即可查看新效果。软件在 `%LOCALAPPDATA%\MorimensWallpaper\imports.tsv` 记录原路径，不会复制或上传本地作品。移除记录会保留原文件。移动项目后请重新导入。

请只运行可信作品。页面使用独立的本地来源，不开放宿主消息通道。默认仅支持离线资源，依赖 CDN、网络接口、跨目录文件、内嵌页面或 Worker 的项目可能无法正常工作。CSS 动画、视频和 `requestAnimationFrame` 可响应暂停。自定义计时器、特定引擎接口和画面构图由作品本身决定。桌面转发鼠标移动，点击交互可在预览窗口测试。

### 显示器与播放设置

| 设置 | 行为 |
| --- | --- |
| 跟随主显示器 | 默认使用 Windows 当前主屏 |
| 固定显示器 | 按设备标识记忆目标。屏幕断开时等待重连，也可手动切换 |
| 跨屏铺展 | 用一幅画面覆盖整个虚拟桌面，按系统排列保留屏幕之间的高度差。不同屏幕不会各自复制一份画面 |
| 构图与亮度 | 完整显示保留原构图，铺满屏幕会裁切边缘。亮度只影响壁纸，范围为 20% 到 100% |
| 帧率与交互 | 支持 15、30、60 FPS 和鼠标交互开关 |
| 全屏暂停 | 仅当前台窗口覆盖目标屏幕时暂停。跨屏时任一目标屏幕全屏都会暂停整幅画面 |
| 电池供电时暂停 | 默认关闭。开启后，断开外接电源自动暂停桌面播放，重新接电后解除该暂停条件 |
| 开机启动 | 默认关闭。开启后，当前用户登录时运行，是否显示窗口由静默启动选项决定。移动程序前请先关闭此项，移动后可重新开启 |
| 静默启动 | 默认关闭。开启后，无论手动运行还是登录启动，都会隐藏主界面，仍然恢复所选壁纸。点击托盘图标或再次双击程序打开主界面 |
| 启动时检查新壁纸 | 默认关闭。开启后仅同步壁纸清单，不自动下载整张壁纸 |
| 关闭到托盘 | 默认开启。取消后点击窗口关闭按钮会结束播放并退出 |

如果希望登录后直接显示上次的壁纸，先应用壁纸，再同时勾选「开机启动」和「静默启动」。用 `MorimensWallpaper.exe --show` 可强制显示主界面。

### 与 Wallpaper Engine 共存

Morimens 优先让出桌面。检测到当前 Windows 会话中的 Wallpaper Engine 播放进程或对应的壁纸窗口后，Morimens 会撤下自己的桌面窗口，保留你的选择。期间可以下载、预览或更换选择。完全退出 Wallpaper Engine 后，Morimens 会尝试自动恢复。只暂停 Wallpaper Engine、关闭它的设置窗口或让它留在托盘时，Morimens 仍会等待。

Morimens 不结束其他壁纸进程，也不修改原来的系统壁纸。检测采用轮询，切换可能有短暂延迟。桌面嵌入依赖 Explorer 窗口结构，部分系统版本或第三方桌面工具可能影响挂载。遇到问题可以先用预览窗口确认 WebGL 工作正常，再停用并重新应用。

### 文件与网络

- 播放器为单个程序。首次启动会在 `%LOCALAPPDATA%\MorimensWallpaper` 写入设置、下载目录和 WebView2 用户数据。如启用了开机启动，请先关闭该设置。退出后删除程序和该目录即可清理，删除目录会移除全部本地壁纸。
- 使用 GitHub Releases 分发播放器，通过 `raw.githubusercontent.com` 获取清单和壁纸。网络需能访问这些地址。播放器校验下载长度和清单中的 SHA-256，通过后再替换文件。校验用于发现损坏，仍需信任仓库发布者。
- 壁纸运行在独立于控制面板的 WebView 中。页面没有宿主消息接口，禁止新窗口、网页下载和外部网络资源。鼠标交互使用光标坐标，不需要键盘钩子。
- Windows 可能对未签名程序显示信誉提示。请从本仓库的 Releases 下载并核对校验值。

## 为壁纸库添加作品

每款壁纸只保留一个可独立运行的 HTML 页面和一张封面。作品名称不带版本号，内容变化通过校验值识别。

1. 将资源、样式和脚本全部内嵌，保存为 `wallpapers/作品名称.html`。页面可实现 `window.wallpaperPropertyListener` 的 `applyGeneralProperties({fps})`、`applyUserProperties(p)` 和 `setPaused(bool)`。构图参数为 `p.fill.value` 或 `p.fit.value`，鼠标参数为 `p.mouselight.value` 或 `p.cursor.value`。宿主向画布传入鼠标移动事件。首帧完成时设置 `window.morimensReady=true`，加载失败设置 `window.morimensError=true`。
2. 添加 `covers/英文标识.jpg` 或 PNG，在 `tools/catalog.py` 中增加一行作品信息。更新已有壁纸时保持英文标识不变。
3. 运行 `python tools/catalog.py`，确认 HTML、封面和 `catalog.tsv` 一起提交到 main。用户检查新壁纸即可获得更新。GitHub 缓存生效可能需要几分钟。

## 从源码构建

使用带 Windows SDK 和桌面 C++ 工具的 VS 2019 或更新版本，在 **x64 Native Tools Command Prompt** 下运行：

```powershell
pwsh -NoProfile -File build.ps1 -Tests
build\check.exe online
```

构建脚本下载并校验固定版本的 Microsoft.Web.WebView2 NuGet 包，静态链接 WebView2Loader 和 C++ 运行库。输出在 `build\MorimensWallpaper.exe`。第二条命令为可选联网测试，测试下载写入 `build\check`。重新分发程序时请保留 WebView2 的 [LICENSE](WebView2-LICENSE.txt) 和 [NOTICE](WebView2-NOTICE.txt)。

壁纸中的角色及原始美术素材归相应权利人所有。公开展示作品不代表授予素材的商业使用许可。

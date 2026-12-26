# 雾景 · Mist Wallpaper

轻量的 Windows x64 交互动态壁纸播放器。使用 C++、Win32 和系统 WebView2，无需 Steam 或 Wallpaper Engine。

**[下载 Windows 免安装版](https://github.com/Bald-Potato/MistWallpaper/releases/latest/download/MistWallpaper-Windows-x64.zip)** · [查看发行说明和校验值](https://github.com/Bald-Potato/MistWallpaper/releases/latest)

| 拉蒙娜动态壁纸 | 塔薇动态壁纸 |
| --- | --- |
| ![拉蒙娜动态壁纸](covers/ramona.png) | ![塔薇动态壁纸](covers/tawi.jpg) |
| 风吹发梢，光点跟随鼠标移动 | 轻移鼠标，拨动流淌的墨色 |

## 使用

1. 解压后运行 `MistWallpaper.exe`。首次运行若提示缺少 WebView2，请从[微软官网](https://developer.microsoft.com/microsoft-edge/webview2/)安装 Evergreen Runtime。需要支持 WebGL 的图形环境。
2. 点击「下载」，下载完成后可「预览」或「应用」。两款壁纸分别约 16.1 MiB 和 8.0 MiB。下载后可离线使用。
3. 播放器支持 15、30、60 FPS，完整显示或铺满裁切，鼠标交互和全屏暂停。首版只在主显示器上播放，预览窗口会临时替代本程序的桌面播放。
4. 播放期间关闭主窗口会收起到系统托盘。点击托盘图标重新打开，右键可暂停或退出。「停用」会取消选择，保留下载文件。「退出雾景」会结束播放，下次启动时恢复上次选择。
5. 点击「检查新壁纸」同步 GitHub 清单。有更新时可手动下载。清单或下载请求失败时可继续使用本地副本。播放器本身通过 Releases 手动更新。

### 与 Wallpaper Engine 共存

雾景优先让出桌面。检测到当前 Windows 会话中的 Wallpaper Engine 播放进程或对应的壁纸窗口后，雾景会撤下自己的桌面窗口，保留你的选择。期间可以下载、预览或更换选择。完全退出 Wallpaper Engine 后，雾景会尝试自动恢复。只暂停 Wallpaper Engine、关闭它的设置窗口或让它留在托盘时，雾景仍会等待。

雾景不结束其他壁纸进程，不修改原来的系统壁纸，也不设置开机启动。检测采用轮询，切换可能有短暂延迟。桌面嵌入依赖 Explorer 窗口结构，部分系统版本或第三方桌面工具可能影响挂载。遇到问题可以先用预览窗口确认 WebGL 工作正常，再停用并重新应用。

### 文件与网络

- 播放器为单个程序。首次启动会在 `%LOCALAPPDATA%\MistWallpaper` 写入设置、下载目录和 WebView2 用户数据。退出后删除程序和该目录即可清理，删除目录会移除全部本地壁纸。
- 使用 GitHub Releases 分发播放器，通过 `raw.githubusercontent.com` 获取清单和壁纸。网络需能访问这些地址。播放器校验下载长度和清单中的 SHA-256，通过后再替换文件。校验用于发现损坏，仍需信任仓库发布者。
- 壁纸运行在独立于控制面板的 WebView 中。页面没有宿主消息接口，禁止新窗口、网页下载和额外网络资源。鼠标交互使用光标坐标，不需要键盘钩子。
- Windows 可能对未签名程序显示信誉提示。请从本仓库的 Releases 下载并核对校验值。

## 为壁纸库添加作品

每款壁纸只保留一个可独立运行的 HTML 页面和一张封面。作品名称不带版本号，内容变化通过校验值识别。

1. 将资源、样式和脚本全部内嵌，保存为 `wallpapers/作品名称.html`。页面可实现 `window.wallpaperPropertyListener` 的 `applyGeneralProperties({fps})`、`applyUserProperties(p)` 和 `setPaused(bool)`。构图参数为 `p.fill.value` 或 `p.fit.value`，鼠标参数为 `p.mouselight.value` 或 `p.cursor.value`。宿主向画布传入鼠标移动事件。首帧完成时设置 `window.mistReady=true`，加载失败设置 `window.mistError=true`。
2. 添加 `covers/英文标识.jpg` 或 PNG，在 `tools/catalog.py` 中增加一行作品信息。更新已有壁纸时保持英文标识不变。
3. 运行 `python tools/catalog.py`，确认 HTML、封面和 `catalog.tsv` 一起提交到 main。用户检查新壁纸即可获得更新。GitHub 缓存生效可能需要几分钟。

## 从源码构建

使用带 Windows SDK 和桌面 C++ 工具的 VS 2019 或更新版本，在 **x64 Native Tools Command Prompt** 下运行：

```powershell
pwsh -NoProfile -File build.ps1 -Tests
build\check.exe online
```

构建脚本下载并校验固定版本的 Microsoft.Web.WebView2 NuGet 包，静态链接 WebView2Loader 和 C++ 运行库。输出在 `build\MistWallpaper.exe`。第二条命令为可选联网测试，测试下载写入 `build\check`。重新分发程序时请保留 WebView2 的 [LICENSE](WebView2-LICENSE.txt) 和 [NOTICE](WebView2-NOTICE.txt)。

壁纸中的角色及原始美术素材归相应权利人所有。公开展示作品不代表授予素材的商业使用许可。

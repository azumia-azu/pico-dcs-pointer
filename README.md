# PICO DCS Pointer 1.1.0 · Windows x64

这是供本地使用的独立 OpenXR 插件，不是 Eagle Dynamics 或 PICO 的官方插件。本机已实测 **PICO Space Pro + PICO 互联（PICO XR Runtime）+ Steam 版 DCS 的单人 VR 座舱**。不承诺其他 OpenXR 运行时、其他头显、多人服务器或完整性检查的兼容性。

## 安装和停用

- **一次安装，以后从 Steam 正常启动（推荐）：** 退出 DCS，完整解压 ZIP，双击一次 `Install.cmd`，不用管理员权限。安装器复制插件到 `%LOCALAPPDATA%\PicoDcsPointer`，并登记当前用户的 OpenXR 自动加载项；不改 DCS、Steam 文件或 VectorXR。之后从 Steam 普通启动，不要以管理员身份运行 Steam 或 DCS，也不要再用脚本启动。插件只在 DCS 的 PICO 串流运行时启用扫描和鼠标，其他 OpenXR 应用或运行时会直接透传。
- **回退：** 双击 `Uninstall.cmd`，再正常重启 DCS。它只移除本插件的当前用户登记，不删除文件、校准或日志。如果只想暂时不动准星，继续用 `Ctrl+Alt+G` 即可；退出游戏不必先关闭准星。
- **便携模式（可选）：** 不想登记到注册表时，用 `Launch-DCS.cmd`。它自动查找 Steam 主目录下的 `steamapps\common\DCS World`。游戏装在其他库时，在启动器旁创建纯文本 `DCS_ROOT.txt`，第一行写**不带引号**的游戏文件夹完整路径（里面应有 `bin\DCS.exe`）。也可设 `PICO_DCS_ROOT`，优先级高于文本文件。
- `Install.cmd --check`、`Uninstall.cmd --check`、`Launch-DCS.cmd --check` 只读预检，不启动游戏或写注册表。`%LOCALAPPDATA%\PicoDcsPointer-calibration.txt` 沿用原来的文件和格式；发布包不含个人校准或日志。

## 首次试飞

1. 退出 DCS。Steam 保持登录，连接 PICO 互联、校准眼动，使用之前探针通过时的 PICO XR Runtime。
2. 安装后从 Steam 启动 DCS，在 DCS Launcher 点 **开始/Play**。在 DCS **选项 → VR** 中启用 **Use Mouse**，并打开 **Confine cursor to game window**（若你的界面将限制光标选项放在其他页面，只需找到同名设置）。如果手柄光线跟光标抢焦点，先关掉座舱手柄或手部追踪。
3. 在 DCS 控制设置的 **UI Layer** 给 HOTAS 绑定 `as left mouse button`，需要右键则再绑定 `as right mouse button`。插件不发送点击和滚轮。
4. 进支持可点击座舱的飞机单人任务，用停稳的座舱做下面的五点校准。校准通过后按 **Ctrl+Alt+G** 开启眼动指针。用两个没参与校准的相邻座舱控件验证高亮和点击，例如照明面板开关。再按同一快捷键即关闭；失去焦点或结束 VR 会话时也会关闭。

## 五点座舱校准

1. DCS 游戏窗口保持前台，坐姿和头的位置不变。先挑五个在同一视野内、容易辨认的位置：**中、左、右、上、下**。四周的点要拉开，左右和上下各覆盖窗口的至少约五分之一；不必看最边缘。
2. 按一次 **Ctrl+Alt+C** 开始，听到中音。校准期间插件不会移动鼠标。
3. 对每个位置：**用真实鼠标把 DCS 光标摆到那一点，不用点击；眼睛看向同一点，停半秒，再按 Ctrl+Alt+C 记录。** 短高音表示已记录，可换下一点；短低音表示这点没记上，保持位置再试一次。
4. 第五点后，长高音表示校准通过，长低音表示点太集中或不一致。通过后再按 **Ctrl+Alt+G**。如果听不到声音，可在跑完后看下面的诊断日志确认。校准途中按 **Ctrl+Alt+G** 或切走窗口会取消本轮。

插件用校准点拟合眼动落点，不沿用旧版的视场估算。只保存拟合参数，不保存原始眼动。相同的 DCS 客户区尺寸与 VR 视图模式可以自动复用；如果改变窗口尺寸、VR 视图模式、镜像裁切，或在重新居中后出现偏差，请重校准。若仍有偏差，请说明是整体偏向同一侧，还是越靠视野边缘偏得越多。

## 准星稳定与单点微调

新版会过滤单帧跳点，短暂丢失追踪后先保持准星；盯住一点时，小变化需要持续朝同一方向才移动准星。明显的视线转移依旧快速跟随。已经保存的五点校准和单点微调不必重做。

如果准星停稳后仍总偏向同一侧，选常用面板附近一个固定点。按 **Ctrl+Alt+T** 暂停眼动指针并开始微调，用真实鼠标把准星放到那个点，头不动、眼睛看同一点约半秒，再按 **Ctrl+Alt+T**。长高音或日志 `Trim PASS` 表示修正已应用，然后按 **Ctrl+Alt+G** 恢复眼动。低音表示此次没有修改原校准（例如没稳住、或待修正距离太大）。**Ctrl+Alt+G** 也可在取点前取消微调。

微调只平移落点，不改变原来的比例。请再用邻近的两个位置检查；如果不同位置的偏差方向不同，或越靠边偏得越多，应重做五点校准，不要反复用单点平移去补。

## 鼠标超控

眼动指针开启时，移动实体鼠标、滚动滚轮或按住鼠标键会暂时接管准星。按住时保持接管；放开按键且停止操作约 **1.25 秒** 后，眼动从鼠标当前位置恢复跟随。不需要按快捷键切来切去，也不会替你点击。需要长时间只用鼠标，仍可用 `Ctrl+Alt+G` 关闭眼动。

鼠标监听只在 DCS 窗口前台且眼动开启时接受实体鼠标活动，只记活动时间，不记录坐标，也不拦截鼠标事件。日志 `Physical mouse override active` / `ended` 表示接管和恢复；如果看到 `watcher unavailable`，该次会话不会驱动眼动鼠标，以免争抢。

诊断日志不保存注视角度：

```powershell
Get-Content "$env:LOCALAPPDATA\PicoDcsPointer.log" -Tail 20
```

启动时会记录 `Layer loaded for DCS` 和 `Tracked gaze sample received`。校准成功会看到 `Calibration PASS`，打开后会看到 `Pointer ON`。没有 `Layer loaded for DCS` 时确认用了普通权限启动 Steam/DCS、当前运行时仍为 PICO；也可用便携启动器区分自动加载问题和眼动问题。

## 从源码构建

这一节只适用于源码目录；直接使用 ZIP 不需要编译。构建要求 Windows x64、Visual Studio / Build Tools（MSVC x64 C++ 工具和 Windows SDK）以及 Windows PowerShell。首次构建需要联网，之后可复用 `.deps` 缓存；不需要安装 DCS，也不依赖同级的 `PicoGazeProbe` 项目。

在源码根目录运行：

```powershell
.\build.cmd
.\Package.cmd
```

- `build.cmd` 自动查找 MSVC x64，调用 `Get-OpenXR.cmd` 下载固定版本的 Khronos OpenXR SDK 1.1.46，核对 SHA-256，再编译、执行自测，并在 `out` 生成 DLL 和 OpenXR 清单。
- `Package.cmd` 可以直接从干净检出运行：它使用独立的临时编译目录，并在 `dist` 生成 ZIP 和 SHA-256 文件。不覆盖已有的同版本发布包。
- **入库内容：** C++ 源码和测试、`.cmd` 脚本、`manifest/` 源清单、说明和第三方声明，以及 `.gitignore`、`.gitattributes`、`.clangd`。`out/` 中的清单是构建副本；不要从 `out/` 入库。`.deps/`、`out/`、`dist/`、本机 `DCS_ROOT.txt` 和校准日志都不入库。

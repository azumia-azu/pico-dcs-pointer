# PICO DCS Pointer 1.1.0 · Windows x64

用于 DCS World VR 座舱的 OpenXR 眼动指针插件，通过 PICO 眼动追踪控制座舱鼠标光标。

已测试环境：**PICO Space Pro + PICO 互联（PICO XR Runtime）+ Steam 版 DCS 单人 VR 座舱**。

## 安装和停用

- **标准安装（推荐）：** 退出 DCS，完整解压 ZIP 后以普通用户权限双击 `Install.cmd`（无需管理员权限）。安装器会将插件复制到 `%LOCALAPPDATA%\PicoDcsPointer`，并登记当前用户的 OpenXR 自动加载项。之后从 Steam 正常启动 DCS 即可（勿以管理员身份运行 Steam 或 DCS）。插件仅在 DCS 的 PICO 串流运行时启用眼动扫描与鼠标控制，其他 OpenXR 应用或运行时会直接透传。
- **卸载：** 双击 `Uninstall.cmd` 移除本插件的当前用户 OpenXR 登记（保留插件文件、校准与日志），然后重启 DCS。如需临时停用准星，按 `Ctrl+Alt+G` 即可。
- **便携模式（可选）：** 不想写入注册表时，使用 `Launch-DCS.cmd` 启动。它会自动查找 Steam 主目录下的 `steamapps\common\DCS World`；如游戏安装在其他目录，可在启动器旁创建纯文本 `DCS_ROOT.txt`，首行填写游戏目录完整路径（不带引号，需包含 `bin\DCS.exe`），或设置环境变量 `PICO_DCS_ROOT`（优先级高于文本文件）。
- **只读预检：** `Install.cmd --check`、`Uninstall.cmd --check`、`Launch-DCS.cmd --check` 仅做环境检查，不会写入注册表或启动游戏。

## 首次试飞

1. 退出 DCS 并保持 Steam 登录，连接 PICO 互联、完成眼动校准，确认当前 OpenXR 运行时为 PICO XR Runtime。
2. 从 Steam 启动 DCS，在 DCS Launcher 点击 **开始/Play**。在 DCS **选项 → VR** 中开启 **Use Mouse** 与 **Confine cursor to game window**。若手柄光线与光标抢焦点，可先关闭座舱手柄或手部追踪。
3. 插件只控制光标移动，不发送点击和滚轮。请在 DCS 控制设置的 **UI Layer** 为 HOTAS 绑定 `as left mouse button`（需要右键时再绑定 `as right mouse button`）。
4. 进入支持可点击座舱的单人任务，保持座舱静止，按下面步骤完成五点校准。校准通过后按 **Ctrl+Alt+G** 开启眼动指针；再按一次、窗口失去焦点或结束 VR 会话时会自动关闭。

## 五点座舱校准

1. 保持 DCS 窗口前台且坐姿、头部位置稳定。在视野内挑选 **中、左、右、上、下** 五个易辨认的位置；四周的点需拉开间距，左右和上下各覆盖窗口的至少约五分之一（不必看最边缘）。
2. 按一次 **Ctrl+Alt+C** 开始校准（听到中音提示，校准期间插件不会移动鼠标）。
3. 对每个位置：**用真实鼠标将 DCS 光标移到该点（不用点击），眼睛看向同一点并停顿约半秒，再按 Ctrl+Alt+C 记录。** 短高音表示已记录，短低音表示未记上（保持位置重试即可）。
4. 第五点后，长高音表示校准通过，长低音表示点位太集中或不一致。通过后按 **Ctrl+Alt+G** 开启指针。校准途中按 **Ctrl+Alt+G** 或切走窗口会取消本轮校准。

校准结果保存于 `%LOCALAPPDATA%\PicoDcsPointer-calibration.txt`，相同的 DCS 客户区尺寸与 VR 视图模式会自动复用；若改变窗口尺寸、VR 视图模式、镜像裁切，或在重新居中后出现偏差，请重新校准。

## 准星稳定与单点微调

准星会过滤单帧跳点，并在短暂丢失追踪时先保持位置；盯住一点时，只有持续朝同一方向的小变化才会移动准星，明显的视线转移仍会快速跟随。

如果准星停稳后仍整体偏向同一侧，可在常用面板附近选一个固定参考点进行单点微调：

1. 按 **Ctrl+Alt+T** 暂停眼动指针并开始微调（取点前按 **Ctrl+Alt+G** 可取消）。
2. 用真实鼠标将准星移到参考点，保持头部不动并注视同一点约半秒，再按 **Ctrl+Alt+T** 确认。
3. 长高音（日志 `Trim PASS`）表示修正已应用，随后按 **Ctrl+Alt+G** 恢复眼动；低音表示未修改原校准（例如注视未稳或待修正距离太大）。

单点微调只整体平移落点，不改变原有比例；如果不同位置的偏差方向不同，或越靠视野边缘偏得越多，请重做五点校准。

## 鼠标超控

眼动指针开启时，移动实体鼠标、滚动滚轮或按住鼠标键会暂时接管准星。按住时保持接管；放开按键且停止操作约 **1.25 秒** 后，眼动从当前鼠标位置恢复跟随。如需长时间只用实体鼠标，可用 **Ctrl+Alt+G** 关闭眼动。

日志 `Physical mouse override active` / `ended` 表示接管和恢复；如果出现 `watcher unavailable`，该次会话不会驱动眼动鼠标，以免争抢控制。

## 诊断日志

查看 `%LOCALAPPDATA%\PicoDcsPointer.log` 末尾内容：

```powershell
Get-Content "$env:LOCALAPPDATA\PicoDcsPointer.log" -Tail 20
```

- 正常启动会记录 `Layer loaded for DCS` 和 `Tracked gaze sample received`
- 校准成功对应 `Calibration PASS`，开启指针对应 `Pointer ON`
- 若没有 `Layer loaded for DCS`，请确认 Steam 与 DCS 均以普通权限启动、当前运行时为 PICO，也可用 `Launch-DCS.cmd` 区分自动加载问题与眼动问题

## 从源码构建

构建环境要求 Windows x64、Visual Studio / Build Tools（MSVC x64 C++ 工具和 Windows SDK）以及 Windows PowerShell，无需安装 DCS。首次构建需要联网，之后可复用 `.deps` 缓存。

在源码根目录运行：

```powershell
.\build.cmd
.\Package.cmd
```

- `build.cmd`：自动查找 MSVC x64，调用 `Get-OpenXR.cmd` 下载并核对 Khronos OpenXR SDK 1.1.46（SHA-256），随后编译、执行自测，并在 `out` 生成 DLL 和 OpenXR 清单。
- `Package.cmd`：使用独立的临时编译目录构建，并在 `dist` 生成发布 ZIP 与 SHA-256 文件（不会覆盖已有的同版本发布包）。

# 架构

SN2Loader 是单个代理 DLL：游戏加载 `dwmapi.dll` 时先加载同目录的同名 DLL，
`DllMain` 起一个 worker 线程，之后所有工作都在那里完成。插件通过
`mods/` 目录被发现，不链接加载器，只拿到一张 C ABI 函数表。

## 组件

| 文件 | 职责 |
|---|---|
| `loader/src/proxy.cpp` | 代理导出：4 个 `Dwm*` 空实现 |
| `loader/src/dllmain.cpp` | 进程附加 / 退出；导出 `Sn2Loader_WaitReady` |
| `loader/src/loader.cpp` | 启动顺序、`Sn2Api` 实现、运行期关闭 |
| `loader/src/paths.cpp` | 定位模块目录，创建 `mods/`、`logs/`、`config/`，只读目录回退 |
| `loader/src/log.cpp` | 线程安全文件日志，8MB 轮转 |
| `loader/src/config.cpp` | `config/loader.ini` 解析 |
| `loader/src/json.cpp` | 无依赖 JSON 解析器 |
| `loader/src/manifest.cpp` | `mod.json` 校验、版本比较 |
| `loader/src/sha256.cpp` | 插件 DLL 完整性校验 |
| `loader/src/plugin_loader.cpp` | 发现、校验、依赖排序、加载、失败清理 |
| `loader/src/hook_manager.cpp` | 唯一 MinHook 实例、所有权、目标校验 |
| `loader/src/symbols.cpp` | 符号名 → 游戏地址 |
| `loader/src/commands.cpp` | 命令注册/分发、插件上下文 |
| `loader/src/shell.cpp` | 命令历史、输出缓冲（平台无关） |
| `loader/src/overlay.cpp` | hook `ImGui::Render`、绘制 shell、WndProc 输入、看门狗 |

## 启动顺序

1. `DllMain` 只创建 event 和线程。
2. 解析目录，打开 `logs/loader.log`。
3. 读 `config/loader.ini`，设置日志级别。
4. `hooks_init()`：初始化唯一的 MinHook。
5. 注册内置命令。
6. `safe_mode` 为真 → 不装 overlay、不加载插件，结束。
7. `overlay_init()`：校验 `ImGui::Render` 前导码，安装绘制钩子。
   失败只记录，插件仍继续加载。
8. 崩溃标记：`config/plugins.loading` 存在说明上次加载期间异常退出，
   本次跳过插件并删除标记；否则写标记 → 加载插件 → 删除标记。
9. 记录 `loader ready: N plugin(s), M command(s)`。

## 钩子

- 全进程只有一个 MinHook 实例。
- `hook_install` 只接受游戏主模块内的地址；同一地址只能有一个钩子。
- 每次安装都记录拥有者插件；`hook_remove` 只能移除自己的。
- 插件初始化失败时，加载器反向清理：命令 → 绘制回调 → 钩子。
- 运行期从不 `FreeLibrary` 已加载的插件，避免回调指向已卸载的代码。

## 符号

`loader/src/engine_offsets.h` 由 `tools/gen_symbols.py` 从游戏自带 PDB 生成，
集中所有 RVA。`symbols` 命令可以列出全部符号或查询单个：

```
symbols
symbols ImGui::Render
```

插件不持有 RVA，只通过 `resolve_symbol("ImGui::Render")` 取地址；换游戏版本
只需重新生成表并重编加载器，插件不用重编。

## 安全模式与崩溃恢复

- `safe_mode = true`：完全不装钩子、不加载插件，只写日志。
- 崩溃标记：插件加载期间写入 `config/plugins.loading`，加载结束删除。
  若进程在期间崩溃，下次启动检测到标记，跳过插件一轮，避免崩溃循环。
- 插件清单可带 `sha256`，加载前校验 DLL；不匹配拒绝加载。
- 插件按 `requires` 拓扑排序，缺失/版本不足/成环只跳过相关插件。
- 绘制回调有 8ms 看门狗，连续 60 帧超时自动注销。

## 已知限制

- 只支持构建 `engine_offsets.h` 里记录的那一版（当前 `335_TEST_RELEASE02DEV_CL-142521_B-138`）；
  前导码不匹配就保持空闲并写日志。游戏更新后重跑 `tools/gen_symbols.py`。
- 游戏用 Raw Input 时不发送 `WM_CHAR` 的场景由 keydown 回退覆盖；一旦收到过 `WM_CHAR`
  就改以它为唯一输入源，避免重复输入。
- 与旧版独立 mod 不能共存：`tbs.dll` 小地图和独立 `dwmapi.dll` 联机 mod
  都会各自创建 MinHook，必须迁移成插件。
- 没有真正沙箱；访问违例只会记录，不能就地恢复。
- 与旧版独立 mod 不能共存：`dwmapi.dll` 槽只有一个，装 loader 就不能再放独立 mod 的同名 DLL。
- 不支持热卸载插件，`reload` 命令尚未实现。

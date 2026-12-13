# SN2Loader

统一的《深海迷航 2》模组加载器：**一个代理 DLL + 一个 `mods/` 目录 + 一套 C ABI SDK**。

- 只占一个 DLL 劫持槽（`dwmapi.dll`），不需要 UE4SS、不需要 Lua、不需要 `.pak`。
- 整个进程只有一个 MinHook 实例，插件之间不会再互相覆盖钩子。
- 所有地址来自游戏自带的 PDB，脚本生成，插件只按名字取符号。
- 游戏内 `~` 控制台，插件命令和内置命令共用同一套 shell。
- 加载前做完整性与依赖校验，出问题只禁用对应插件，不拖垮游戏。

支持 Steam **experimental** 构建。当前 `engine_offsets.h` 对应
`335_TEST_RELEASE02DEV_CL-142521_B-138`（游戏内显示 `0.2.0.2-142521`），
已实机验证。

## 特性

| 能力 | 说明 |
|---|---|
| 单槽加载 | 游戏导入的 `dwmapi.dll` 被替换为 loader，`DllMain` 只起线程，其余工作在 worker 完成 |
| 插件发现 | 只认 `mods/<id>/mod.json`；散落 DLL、路径逃逸、非 x64、哈希不符全部拒绝 |
| 依赖排序 | `requires` 拓扑排序，缺失/版本不足/成环只跳过相关插件 |
| 完整性 | 可选 `sha256` 校验插件 DLL（内置 SHA-256，无第三方依赖） |
| 崩溃恢复 | 加载期间写标记，异常退出后下次启动自动跳过一轮插件 |
| 单一 MinHook | 插件通过 `Sn2Api.hook_install` 使用 loader 的实例；同一地址只有一个钩子，按插件隔离所有权 |
| 符号服务 | `Sn2Api.resolve_symbol("ImGui::Render")`；`symbols` 命令可查询/列出 |
| 渲染 | loader 独占 `ImGui::Render`，插件注册 `register_draw` 回调，8ms 看门狗 |
| 控制台 | `~` 唤起，命令历史、插件命令、`help/config/mods/hooks/symbols` |
| 日志 | `logs/loader.log`，8MB 轮转；插件日志自动带 id |

## 架构

```
Binaries/Win64/
  dwmapi.dll            loader（代理 + MinHook + shell + 服务）
  mods/<id>/mod.json    插件清单
  mods/<id>/<id>.dll    插件
  logs/loader.log
  config/loader.ini
```

```
DllMain ── worker ──> paths/log/config ──> hooks_init ──> overlay(ImGui::Render)
                                                     └──> plugin scan
                                                           ├─ 清单/哈希/PE 校验
                                                           ├─ 依赖拓扑排序
                                                           └─ SN2_PluginEntry(api)
```

插件拿到的是 `sdk/include/sn2/sn2.h` 里的 `Sn2Api` 函数表，不链接 loader，
也不需要知道 RVA。细节见 [`docs/architecture.md`](docs/architecture.md)。

## 构建

需要 MinGW-w64（UCRT）与 CMake ≥ 3.20：

```sh
cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-ucrt.cmake
cmake --build build-win
ctest --test-dir build-win --output-on-failure
```

产物：

```
build-win/loader/dwmapi.dll
build-win/examples/hello-plugin/hello.dll
build-win/examples/base-plugin/base.dll
```

平台无关的单元测试（JSON / 清单 / 配置 / shell / 命令 / SHA-256 / 符号表）可以
直接用本机编译器跑：

```sh
cmake -S . -B build-host -G Ninja
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

## 安装

```sh
# 自动定位 Steam 库
python tools/deploy.py

# 或显式指定 Binaries/Win64
python tools/deploy.py --game-dir /path/to/Subnautica2/Subnautica2/Binaries/Win64
```

把 `dwmapi.dll` 复制到游戏的 `Binaries/Win64/`，并创建 `mods/`、`logs/`、`config/`。
Linux/Proton 下如果加载不到，加 `WINEDLLOVERRIDES="dwmapi=n,b"`。

发布包（zip 内容直接在 `Binaries/Win64` 根下，解压即用）：

```sh
python tools/package.py    # dist/SN2Loader-<ver>.zip
```

插件有自己的仓库和发布包，按插件自己的说明安装到 `mods/` 下。

## 游戏内控制台

按 `~` 打开，`Enter` 执行，`Esc` 关闭，上下键翻历史。

- `Ctrl+C`：输入框有内容时复制输入，否则复制控制台最近 200 行。
- `Ctrl+V` / `Shift+Insert`：粘贴剪贴板文本（只保留可打印 ASCII）。

> Linux/Proton：粘贴依赖 Wine 能看到 X11 剪贴板。纯 Wayland 合成器如果没有把
> Wayland 剪贴板桥接到 X11（例如 niri 默认不桥接），从浏览器等原生 Wayland 程序
> 复制的内容在游戏里读不到；此时可在游戏内先 `Ctrl+C` 再从别处粘贴，或运行一个
> X11 剪贴板桥接工具（如 `wl-clipboard-x11`）。Windows 下无此限制。

| 命令 | 作用 |
|---|---|
| `help [命令]` | 命令列表 / 单条帮助 |
| `mods` / `plugins` | 已加载插件 |
| `hooks` | 钩子列表与目标地址 |
| `symbols [名字]` | 符号表 / 单个符号地址 |
| `config` | 当前生效配置 |
| `version` | loader 版本 |
| `clear` | 清屏 |
| `echo ...` | 原样输出 |

插件注册的命令出现在 `plugin commands` 分组里，执行时自动带上插件上下文。

## 插件开发

最小插件：

```cpp
#include <sn2/sn2.h>

SN2_PLUGIN_ENTRY(api) {
    if (api == nullptr || api->struct_size < sizeof(Sn2Api) ||
        api->abi_version != SN2_ABI_VERSION) {
        return 1;
    }
    api->log(SN2_LOG_INFO, "hello from my mod");
    return 0;
}
```

```json
{
  "id": "my-mod",
  "version": "0.1.0",
  "abi": 1,
  "compiler": "mingw-w64",
  "crt": "ucrt",
  "arch": "x64"
}
```

```cmake
include(${SN2_SDK_DIR}/cmake/sn2-plugin.cmake)
add_library(my_mod SHARED src/main.cpp)
sn2_add_plugin(my_mod)
set_target_properties(my_mod PROPERTIES OUTPUT_NAME "my-mod")
```

可用接口：`log`、`print`、`register_command`、`hook_install`、`hook_remove`、
`register_draw`、`resolve_symbol`。完整清单字段、版本规则和安全约束见
[`docs/plugin-sdk.md`](docs/plugin-sdk.md)。

参考实现：

- `examples/base-plugin`：最小插件 + 命令。
- `examples/hello-plugin`：声明 `requires: base`，演示依赖排序与绘制回调注册。

## 配置

`config/loader.ini`（键名不区分大小写，`#`/`;` 开头为注释）：

```ini
console_enabled = true    ; false = 只关 shell，插件绘制仍生效
console_key = ~           ; 支持 ~ 或 F1..F12
log_level = info          ; trace/debug/info/warn/error
safe_mode = false         ; true = 不装钩子、不加载插件
plugin_load_delay_ms = 0  ; 进游戏后延迟加载插件
```

## 游戏更新后

`loader/src/engine_offsets.h` 是生成文件，包含 RVA、build label 和前导码：

```sh
python tools/gen_symbols.py           # 需要 SN2_GAME_DIR 或 SN2_DIR
python tools/gen_symbols.py --verify  # 不写文件，校验头文件与当前安装
```

生成器找不到任一符号就非零退出，不会写半张表。换版本后重编 loader；
插件按名字取地址，通常不用重编。

槽位审计（确认没有别的模块从 `dwmapi.dll` 导入我们没实现的函数）：

```sh
python tools/import_audit.py
```

## 从 PDB 反查结构

`pdb_layout.py` 只按精确名字打印成员偏移；另外两个工具补上它答不了的问题：

```sh
python tools/find_type.py TextHistory   # 名字记不准：按子串搜全部 class/struct/union
python tools/type_at.py 0x1AE650        # 成员是 TArray/指针：把 type index 展开成名字
```

`type_at.py` 会展开一层 `LF_ARRAY` / `LF_POINTER` / `LF_MODIFIER`，
所以 `pdb_layout.py` 打印出的 `type 0x...` 能直接喂进去。两者都是纯读，
和 `pdb_layout.py` 共用同一个 PDB 定位逻辑。

实测 `ImGuiIO::MouseDown`（`pdb_layout.py` 报 `+0xE0 type 0x1AE650`）：

```
$ python tools/type_at.py 0x1AE650
LF_ARRAY elem=48 size=5
  T_BOOL08 (primitive 0x30)
```

即 `bool[5]`，按 `+i*1` 逐字节取，不是 32 位掩码。`0x30` 是 `CVINFO.h` 的
`T_BOOL08`，不是 TPI 记录 —— 下标小于 `0x1000` 的一律按原始类型处理。
名字是 `T_BOOL08` 而不是 `bool`：小于 `0x1000` 的码只说明位宽，不区分
`bool`/有符号/无符号。

前向声明会自动跟到定义（成员 type index 常指向前向声明）：

```
$ python tools/type_at.py 0x684568
LF_STRUCTURE 'ImVec2' size=0 (forward decl -> resolving definition)
  LF_STRUCTURE 'ImVec2' size=8
```

## 仓库结构

```
loader/          代理、插件加载、钩子、符号、shell、overlay
sdk/             C ABI 头文件与插件 CMake 辅助
examples/        base-plugin、hello-plugin
tests/           单元测试与 Wine smoke test
tools/           gamepaths / gen_symbols / import_audit / deploy / package
                 / pdb_layout / find_type / type_at
docs/            architecture、plugin-sdk
cmake/           MinGW UCRT 交叉编译工具链
```

## 状态与限制

已完成并验证：L0–L4（加载器、SDK、钩子、符号、shell、依赖/哈希/崩溃恢复/看门狗）。

限制：

- 只支持 experimental 构建，且与生成的符号表绑定；前导码不匹配时保持空闲。
- 进程内没有沙箱；插件崩溃只能定位，不能恢复。
- 插件运行期不卸载，`reload` 尚未实现。
- 同一时间只能有一个占用 `dwmapi.dll` 槽的 mod；旧版独立 mod 需要迁移成插件。
- 小地图、联机等现有 mod 尚未迁移为插件。

## 许可

MIT，见 [LICENSE](LICENSE)。内嵌 MinHook 为 BSD 2-Clause，见
[`loader/third_party/minhook/LICENSE.txt`](loader/third_party/minhook/LICENSE.txt)。

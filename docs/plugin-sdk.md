# SN2Loader 插件 SDK

加载器把一个代理 DLL（`dwmapi.dll`）放进游戏目录，由它发现并加载
`mods/<id>/` 下的插件。插件是普通 DLL，不链接任何 loader 库，只依赖
`sdk/include/sn2/sn2.h`。

## 目录结构

```
Binaries/Win64/
  dwmapi.dll              <- 加载器（代理槽）
  mods/
    <id>/
      mod.json            <- 清单
      <id>.dll            <- 插件
      ...                 <- 插件自己的资源
  logs/
    loader.log
  config/
    loader.ini
```

## mod.json

```json
{
  "id": "my-mod",
  "name": "My Mod",
  "version": "1.2.0",
  "abi": 1,
  "compiler": "mingw-w64",
  "crt": "ucrt",
  "arch": "x64",
  "entry": "SN2_PluginEntry",
  "dll": "my-mod.dll",
  "sha256": "…64 hex…",
  "requires": [
    { "id": "base", "min_version": "0.1.0" }
  ]
}
```

| 字段 | 必填 | 规则 |
|---|---|---|
| `id` | 是 | `[a-z0-9][a-z0-9_-]{0,63}`，全局唯一 |
| `version` | 是 | 点分数字，用于依赖比较 |
| `abi` | 是 | 必须等于 `SN2_ABI_VERSION`（当前 1） |
| `compiler` | 是 | 必须 `mingw-w64` |
| `crt` | 是 | 必须 `ucrt` |
| `arch` | 是 | 必须 `x64` |
| `name` | 否 | 默认取 `id` |
| `entry` | 否 | 默认 `SN2_PluginEntry` |
| `dll` | 否 | 默认 `<id>.dll`，只能是单个文件名 |
| `enabled` | 否 | `false` 时不加载 |
| `sha256` | 否 | 记录后加载前校验，不匹配拒绝加载 |
| `requires` | 否 | 依赖列表；缺失、版本过低或成环时该插件被跳过 |

未知字段会被拒绝，避免拼写错误静默生效。

## 入口

```cpp
#include <sn2/sn2.h>

SN2_PLUGIN_ENTRY(api) {
    if (api == nullptr || api->struct_size < sizeof(Sn2Api) ||
        api->abi_version != SN2_ABI_VERSION) {
        return 1;
    }
    api->log(SN2_LOG_INFO, "hello");
    return 0;
}
```

- 返回 0 = 加载成功；非 0 = 初始化失败，加载器会注销该插件注册的命令、绘制回调和钩子。
- 异常不得穿过 DLL 边界；加载器会 catch，但插件应自己处理。
- 插件不会被 `FreeLibrary`：运行时只有注销回调，代码一直留在进程里。

## API

```c
typedef struct Sn2Api {
    uint32_t struct_size;
    uint32_t abi_version;
    const char* (*loader_version)(void);
    void (*log)(int level, const char* message);
    int (*register_command)(const char* name, const char* help, Sn2CommandFn fn, void* user);
    int (*hook_install)(const char* name, void* target, void* detour, void** original);
    int (*hook_remove)(void* target);
    void (*print)(const char* text);
    int (*register_draw)(Sn2DrawFn fn, void* user);
    void* (*resolve_symbol)(const char* name);
} Sn2Api;
```

- `log`：写 `logs/loader.log`，自动带插件 id。
- `print`：写日志并显示在游戏内 shell。
- `register_command`：命令在 shell 中执行，执行期间插件上下文自动切到该插件。
  返回 0 成功、1 参数错误、2 重名、3 不在插件上下文。
- `hook_install` / `hook_remove`：走加载器唯一的 MinHook 实例。
  - 目标必须在游戏主模块内，否则拒绝。
  - 同一地址只能挂一个钩子；已存在时返回失败。
  - 钩子归属调用插件，别的插件不能移除。
- `register_draw`：注册 `void (*)(void* draw_list, void* io, void* user)`，
  每帧在 `ImGui::Render` 之前调用，与 shell 是否打开无关。
  参数是游戏内的 `ImDrawList*` 与 `ImGuiIO*`，插件自行按版本解析布局。
  回调超过 8ms 会警告，连续 60 帧超时会被自动注销。
- `resolve_symbol`：把符号名解析成游戏内地址；未知或镜像不匹配返回 `NULL`。

`Sn2Api` 只允许在末尾追加字段；插件必须检查 `struct_size` 与 `abi_version`。

## 构建

```cmake
include(${SN2_SDK_DIR}/cmake/sn2-plugin.cmake)
add_library(my_mod SHARED src/main.cpp)
sn2_add_plugin(my_mod)
set_target_properties(my_mod PROPERTIES OUTPUT_NAME "my-mod")
```

`sn2_add_plugin` 会自动设置 C++20、`-mcrtdll=ucrt`、
`-static -static-libgcc -static-libstdc++`，保证插件不依赖
`libstdc++-6.dll` / `libgcc_s_seh-1.dll` / `libwinpthread-1.dll`。

## 安全规则

1. 只依赖官方 SDK 头文件，不链接 loader、不调用未导出的符号。
2. 不在 `DllMain` 里做 IO、MinHook、加载其它 DLL。
3. 钩子回调必须调用原函数（或明确说明为什么可以跳过）。
4. 绘制回调保持轻量：缓存数据、按需重算，不要在每帧扫描全场景。
5. 修改游戏状态的插件要自己考虑多人同步；加载器不做任何同步。

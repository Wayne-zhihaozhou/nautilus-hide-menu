# nautilus-hide-menu

在 GNOME Files（Nautilus，GTK4 版）的**右键菜单**里去掉三个内置项：

| 菜单文字（中文） | 菜单文字（英文） | 底层动作名 |
|---|---|---|
| 压缩… | C_ompress… | `view.compress` |
| 邮件发送 / 发送邮件… | Email… | `view.send-email` |
| 移动到回收站 | Mo_ve to Trash | `view.move-to-trash` |

> 只隐藏**菜单项**。`Delete` 键、`Ctrl+X`、拖拽等其余操作路径不受影响（这是本方案刻意追求的效果，见「原理」第 4 节）。

---

## 1. 效果

右键一个文件夹/文件时：

- ✅ 不再出现「压缩…」
- ✅ 不再出现「邮件发送…」
- ✅ 不再出现「移动到回收站」
- ✅ 「移动到…」「复制到…」「重命名」「属性」等其它项照常显示
- ✅ `Delete` 键仍可删除文件（照常进回收站）

---

## 2. 目录结构

```
nautilus-hide-menu/
├── Makefile              # 编译 / 安装 / 卸载 / 重启 / 校验
├── README.md             # 本文档（含维护说明）
├── src/
│   └── hide-menu.c       # 扩展源码（唯一需要改的文件）
└── scripts/
    ├── install.sh        # 一键：编译 + 安装 + 重启
    └── uninstall.sh      # 一键：移除 + 重启（恢复原状）
```

产物：`libhide-menu.so`（约 18 KB），安装到
`/usr/lib/x86_64-linux-gnu/nautilus/extensions-4/`。

---

## 3. 依赖

| 包 | 用途 |
|---|---|
| `libnautilus-extension-dev` | `nautilus-extension.h` + `libnautilus-extension-4.pc` |
| `libgtk-4-dev` | GTK4 头文件（`gtk/gtk.h`）及 `gtk4.pc` |
| `gcc`, `pkg-config` | 编译 |

```bash
sudo apt install libnautilus-extension-dev libgtk-4-dev gcc pkg-config
```

> 注意：pkg-config 名为 **`libnautilus-extension-4`**（带 `-4`），不是 `libnautilus-extension`。

---

## 4. 原理（重要，维护必读）

### 4.1 右键菜单是怎么拼出来的

Nautilus 46 的右键菜单**不是**由扩展拼出来的，而是：

1. 菜单模型来自编译进 `/usr/bin/nautilus` 的 GResource：
   `/org/gnome/nautilus/ui/nautilus-files-view-context-menus.ui`
   其中每个 `<item>` 形如：

   ```xml
   <item>
     <attribute name="label" translatable="yes">C_ompress…</attribute>
     <attribute name="action">view.compress</attribute>
     <attribute name="hidden-when">action-disabled</attribute>
   </item>
   ```

2. 这些 `view.*` 动作注册在 `NautilusFilesView` 的私有 `GActionGroup` 里，并通过
   `gtk_widget_insert_action_group(window, "view", group)` 挂到**窗口 widget** 上。
   源码位置：`nautilus-files-view.c` 的 `connect_inner_view()`。

3. 右键时 `nautilus_files_view_pop_up_selection_context_menu()` 用这份 GMenuModel
   创建 `GtkPopoverMenu` 弹出。

### 4.2 关键点：`hidden-when="action-disabled"`

GTK 渲染菜单行时，会实时查询该行 action 在**当前控件继承链**里的 enabled 状态；
disabled 就把整行隐藏。**每次弹菜单都会重新查**，所以这是可持续的。

→ 结论：**只要让这三个 action 呈现为“禁用”，菜单项就会消失。**

### 4.3 难点：GTK4 没有任何 API 能读到 widget 的 action group

- 只有 `gtk_widget_insert_action_group()`，**没有** `gtk_widget_lookup_action_group()` /
  `gtk_widget_get_action_group()`（GTK4 已移除，`nm -D libgtk-4.so` 可验证）。
- 因此无法拿到 nautilus 那个私有 `view` 组去禁用其中动作。

### 4.4 解法：利用 GTK4 的「按动作名继承」+ 在弹层上插影子组

GTK4 文档（`gtk_widget_insert_action_group`）明确：

> 继承是按**单个 action** 计算的。即使插入了一个前缀为 `prefix` 的组，
> 只要该组里**没有同名的 action**，其余 `prefix.*` 仍会从父控件继承。

实验验证（本项目开发时做过 A/B 测试）：

| 操作 | 结果 |
|---|---|
| 在**同一个** widget 上用同名 `view` 再插一个组 | **替换**原组（其它 `view.*` 全丢，灾难） |
| 在**子** widget 上插同名 `view` 组 | 只遮蔽组内同名 action，其余**正常继承**父级 ✅ |

于是本项目：

1. 注册一个 `NautilusMenuProvider`，让 nautilus 用 GModule 把本 `.so` 加载**进自己的进程**；
2. 在每次菜单请求（`get_file_items` / `get_background_items`）时启动一轮
   **限时、有限次**的扫描（`g_timeout_add(16ms)`，最长 3 秒，命中即停）：
   每个 tick 遍历窗口控件树，给已显示的 `GtkPopover` 插影子组。
   因为 `get_file_items` 早于弹层 map 执行（首次 tick 时菜单还不存在），需要几次短重试；
   但重试**次数有上限**，补完影子组立刻删源，所以无论右键菜单在「哪一刻」弹出
   （空白处右键、左键选中后再右键）都能覆盖，且不占 CPU。
   ⚠️ 早期版本用的是 `g_idle_add` + `G_SOURCE_CONTINUE` 的**永久轮询**，
   那会让主循环永无空闲、单核 100% 空转（`--gapplication-service` 次级实例还会
   因此赖着不退出），已改掉——见 6 的“CPU 空转”与 7.4；
3. 在**该 Popover 自己身上**插入一个只含 `compress / send-email / move-to-trash`
   三个 **disabled** 动作、前缀为 `view` 的 `GSimpleActionGroup`。

效果：
- Popover（及其菜单行）解析 `view.compress` 时先命中影子组 → disabled → 行被隐藏；
- 其余 `view.*` 在影子组里不存在 → 继续向上继承到 nautilus 的真组 → 正常；
- **Popover 是视图的子控件，不是视图本身**，所以 `NautilusFilesView` 上的
  `Delete` 快捷键（`view.move-to-trash`）解析路径没被动过 → 快捷键照常工作。

一句话：**在弹层这一层“局部遮蔽”三个动作名，而不是把全局动作禁掉。**

### 4.5 为什么不用 Python 扩展

`libnautilus-python.so` 依赖内嵌 Python 能 `import gi`。本机该内嵌解释器隔离运行、
`gi` 找不到（`ModuleNotFoundError: No module named 'gi'`），且它**没有扫描/加载**
自写 `.py`（strace 未见 open）。C 扩展由 nautilus 核心直接 `g_module_open` 加载，
只要符号正确就一定进进程，可靠得多。

---

## 5. 构建与使用

```bash
cd nautilus-hide-menu

# 编译
make                # 产物 libhide-menu.so

# 安装 + 重启 nautilus（需要 sudo 写系统目录）
make install
make restart

# 或者一键脚本
./scripts/install.sh
```

卸载（恢复原菜单）：

```bash
make uninstall && make restart
# 或
./scripts/uninstall.sh
```

校验扩展是否真的加载进 nautilus 进程：

```bash
make verify
# 期望输出：OK: libhide-menu.so 已加载
```

手动版校验：

```bash
pid=$(pgrep -x nautilus | head -1)
grep -o 'libhide-menu[^ ]*' /proc/$pid/maps
```

> 改用**用户级**目录也可（无需 sudo）：把 `.so` 放到
> `~/.local/share/nautilus/extensions-4/` 即可。本机实测系统级目录可用。

---

## 6. 排错

| 现象 | 原因 / 处理 |
|---|---|
| nautilus 启动即崩，日志 `symbol lookup error: undefined symbol: gtk_window_list` | GTK4 无 `gtk_window_list`，需用 `g_application_get_default()` + `gtk_application_get_windows()`（本仓库已修正） |
| `undefined symbol: g_action_group_new_simple` | 正确函数是 `g_simple_action_group_new()` |
| `undefined symbol: g_action_group_add_action / disable_action` | 这两个函数不存在。加动作用 `g_action_map_add_action()`；禁用用 `g_simple_action_set_enabled(a, FALSE)` |
| 编译报 `field 'parent_instance' has incomplete type` | `NautilusMenuProvider` 是接口、实例结构体不公开，**不能**把它当父类。必须 `G_TYPE_OBJECT` + `G_IMPLEMENT_INTERFACE_DYNAMIC` |
| 编译报 `unknown type name NautilusMenuProviderClass` | 接口只有 `NautilusMenuProviderInterface`；自定义类结构体用 `GObjectClass parent_class` |
| 编译报 `G_DEFINE_DYNAMIC_TYPE` 里 `sizeof incomplete type` | 必须先手写 `struct _X` / `struct _XClass` 定义（GObject 宏内部要 sizeof） |
| 菜单没变化 | `make verify` 看是否加载；确认没有旧的 `.py` 扩展在同一目录抢跑；确认重启的是**新**进程 |
| 日志有 `pygobject initialization failed` | `libnautilus-python.so` 的老问题，与本扩展无关，可忽略 |
| 右键后菜单闪一下才消失 | 影子组是在弹层出现后（idle/timeout）才插入的，属预期；不影响最终结果 |
| **nautilus 单核 100%、`--gapplication-service` 实例几十秒都不退出** | 曾用永久 `g_idle_add` 轮询（handler 返回 `G_SOURCE_CONTINUE`）：idle 源永远就绪 → 主循环永不空闲 → 空转。现已改为「菜单请求时触发的限时扫描」（16ms × 最长 3 秒，命中即删源）。用 `ps -o pid,etime,pcpu,args -C nautilus` 可对比验证：空闲时应为 0.0% |
| 旧版扩展残留的空转进程 | 已加载旧 `.so` 的进程不会自愈，`make restart` 或 `nautilus -q` + `kill` 掉旧进程即可 |

重启 nautilus 的稳妥写法（**不要**用 `pkill -f nautilus`，会连自己 shell 一起杀）：

```bash
nautilus -q; sleep 1
pgrep -x nautilus | xargs -r kill
sleep 1
nohup nautilus --new-window "$HOME" >/tmp/nautilus-restart.log 2>&1 &
```

---

## 7. 维护指南

### 7.1 增删要隐藏的菜单项

编辑 `src/hide-menu.c` 顶部数组即可，名字是**不带 `view.` 前缀**的动作名：

```c
static const gchar *TARGET_ACTIONS[] = {
    "move-to-trash", "send-email", "compress", NULL
};
```

改完 `make && make install && make restart`。

### 7.2 如何查某个菜单项对应的动作名（升级 Nautilus 后必做）

菜单定义在二进制资源里，直接抽出来看：

```bash
# 列出资源
gresource list /usr/bin/nautilus | grep context-menus
# -> /org/gnome/nautilus/ui/nautilus-files-view-context-menus.ui

# 抽取并查看
gresource extract /usr/bin/nautilus \
  /org/gnome/nautilus/ui/nautilus-files-view-context-menus.ui \
  | grep -B2 'hidden-when'
```

每行 `<item>` 的 `label` 是显示文字，`action` 是 `view.xxx`，
把 `xxx` 填进 `TARGET_ACTIONS` 即可。

若想看「背景右键菜单」（在空白处右键）对应的项，同一文件里的 `background-menu` 段。

### 7.3 升级 Nautilus 大版本时的检查清单

1. `make verify` 是否仍加载（`.so` 未被 ABI 破坏）；
2. 用 7.2 的命令确认三个动作名是否改名（例如 `compress` → `archive`）；
3. 确认 `hidden-when` 是否仍是 `action-disabled`；
4. 若 GTK 将来提供了读取 action group 的 API，可改为更直接的实现（见 7.4）。

### 7.4 可选改进方向

- **触发时机（已修正）**：早期用 idle+40ms timeout 且只跑一次，导致「先左键选中、再右键」时回调在**选中瞬间**就触发、轮询那时根本没有菜单弹层可打；后来改成常驻 idle 轮询解决了覆盖问题，但引入 CPU 空转（见下条）；现为「请求触发的限时扫描」：`schedule_patch()` 每次菜单请求重置 3 秒截止时间，`scan_tick()` 每 16ms 扫一次、命中或超时即删源，两种右键都覆盖且空闲零开销。
- **CPU 空转（已修正）**：`g_idle_add()` 的源在被移除前**每轮主循环都会就绪**，handler 返回 `G_SOURCE_CONTINUE` 就等于死循环；GTK 主循环因此从不进入休眠，nautilus 单核 100%，并且这种「永远有活干」的进程让 `--gapplication-service` 次级实例迟迟无法退出，表现为「凭空多出两个 nautilus 挂了 40 分钟」。教训：**任何 `G_SOURCE_CONTINUE` 的 idle 源都必须有明确终止条件**。实测同一测试程序：旧实现空闲 2 秒耗 CPU 2.000s，现实现 0.000s。
- **零闪烁（未做）**：若想完全无闪，需在 `get_file_items` 阶段就把影子组挂到「即将成为 popover 父控件」的视图控件上——但那会连带影响 `Delete` 快捷键，故未采用。
- **避免重复插入**：同一 popover 上重复插入同名组是「替换」，幂等但会产生临时对象；当前用 `PATCH_MARK`（`g_object_set_data`）标记已处理 popover，跳过重复插入。
- **配置化**：把 `TARGET_ACTIONS` 改为从 `~/.config/nautilus-hide-menu.conf` 读取。

### 7.5 回滚

```bash
./scripts/uninstall.sh
```

删除 `libhide-menu.so` 并重启 nautilus，菜单立即恢复原样，无其它残留。

---

## 8. 关键代码定位

| 位置（`src/hide-menu.c`） | 作用 |
|---|---|
| `TARGET_ACTIONS[]` | 要隐藏的动作名清单（唯一常用改动点） |
| `make_shadow_group()` | 造一个只含三个 disabled 动作的 `GSimpleActionGroup` |
| `patch_widget()` | 递归遍历控件树，对每个可见 `GtkPopover` 插入影子组；返回本轮是否新补过（用于“命中即停”） |
| `scan_tick()` | 限时扫描的一个 tick：遍历所有窗口补影子组，补到或超过 `scan_deadline` 就 `G_SOURCE_REMOVE` 并清 `scan_source_id`；无窗口时立即停 |
| `schedule_patch()` | 每次菜单请求调用：把 `scan_deadline` 设为 now+3s，若已有扫描在跑则复用（不重复开源），否则 `g_timeout_add(16ms, scan_tick)` |
| `hide_menu_provider_get_file_items()` | 每次右键被调用 → 触发 `schedule_patch()` |
| `G_DEFINE_DYNAMIC_TYPE_EXTENDED(... G_IMPLEMENT_INTERFACE_DYNAMIC ...)` | 注册类型并实现 `NautilusMenuProvider` 接口 |
| `nautilus_module_initialize/list_types` | GModule 入口；`initialize` 里 `register_type(module)` |

---

## 9. 已验证环境

- Ubuntu 24.04，GNOME 46
- `nautilus 1:46.4-0ubuntu0.2`
- `libnautilus-extension-dev 1:46.4-0ubuntu0.2`，GTK `4.14.5`，glib `2.80.0`
- X11 会话
- 验证方式：`libhide-menu.so` 出现在 `/proc/<nautilus-pid>/maps`，且右键菜单中
  三项消失、`Delete` 键仍可用。

---

## 10. 变更记录

- v1.0 — 初版。C 扩展 + 影子动作组方案，隐藏「压缩/邮件发送/移动到回收站」，
  保留快捷键。

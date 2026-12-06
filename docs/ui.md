# 控件层（参考） {#ui}

> 本节是**当前代码**的 `hwshqtb::ui` 参考（不是演进史，也不含"以后要做"）。名称以
> `include/hwshqtb/ui/` 下的声明为准。

## 0. 窗口的三个角色

一个顶层窗口按 Qt 的 `QWindow` / `QPlatformWindow` / `QWidgetWindow` 分成三层，各自只有一件事：

| 角色 | 类 | 是什么 |
|---|---|---|
| 统一窗口接口 | `gui::window_t`（`include/hwshqtb/gui/`） | **具体、可单独使用、可继承**：`device_t`，加帧策略——`update()` 投递的帧请求（`update_request_event_t`，同接收者只留一条）、`repaint()` 的同步出帧、脏区、趟数、呈现、滚动累积、`input_state`、截图。内部只持 `std::unique_ptr<platform_window_t>`，不持任何平台类型 |
| 平台半边 | `gui::platform_window_t` + 它的实现（`src/gui/`） | 公开纯虚接口（构造受保护、不可拷贝、**头文件里没有任何 SDL 类型**）；原生实现 `detail::sdl_platform_window_t` 负责原生窗口、渲染器、引擎、事件源，把原生事件翻成**一步** `interaction_t` 与 lifecycle 上报，并把持久表面以 `gui::backing_store_t*` **交出来**（表面本身不属于平台窗口）。`src/gui/platform_window_factory.*` 是"每个平台只有一份**原生**实现"的唯一落点。第二份实现 `detail::offscreen_platform_window_t` 没有原生窗口，是 `gui::offscreen_window_t` 平台半边：无 video、无显示器也能跑完整帧策略 |
| 部件树宿主 | `ui::widget_world_t` | **不是窗口，是 2D 世界**：`world_t` 的子类——有序顶层 item 列表与整个输入会话（命中/冒泡/指针游标/hover/键盘焦点）都在基类里；它**组合**一个 `gui::window_t`（自建并拥有，或借用调用方的），把树根损伤聚合给窗口，并把帧与输入钩子转进世界（`paint_event` / `input_step` 直接调用，窗口生命周期事件用 `send_event` 派发给世界的 `event()`）。自建窗口时由内部 `detail::tree_window_t : gui::window_t` 提供转发；见下面"宿主是组合，不是窗口" |

判据（这三分存在的理由）：

- **不用宿主时窗口照样能用**：`examples/hello_gui` 只继承 `gui::window_t`，就完成 show / 画 / 收键鼠 /
  存图；
- **`src/ui` 与 `include/hwshqtb/ui` 里零 SDL**：ui 只认 `gui::window_t`、`gui::painter_t`、
  `gui::interaction_t`、`gui::device_event_t` / `gui::input_event_t` 与 gui 的值类型
  （`geometry` / `region_t` / `color_t` / `font_t` …）；
- **帧策略与平台无关**：同一份 `window_t` 帧策略也跑在第二份（无窗口的）平台上，见
  `tests/gui-test/offscreen_window_test.cpp`；
- 帧的调度与呈现（`update()` 投递帧请求、脏区、趟数、整面呈现、滚动累积、输入边沿）全在 `window_t`；原生资源与事件翻译全在
  `platform_window_t` 的实现里；表面的像素（`begin_paint`/`flush`/`scroll`）全在 `backing_store_t` 里；
  顶层内容与路由、会话状态全在 `world_t` / `widget_world_t` 里。

**窗口 → 宿主**是五个窗口钩子：`paint_event()` / `input_step()` 由适配器直接转发到
`world_t::paint_event()` / `dispatch_input()`；`resize_event()` / `focus_out_event()` / `leave_event()` 由适配器用
`core_application::send_event()` 作为事件派发给世界对象，`world_t::event()` 再分派给虚处理器
`resize_event()` / `focus_out_event()` / `leave_event()`（`widget_world_t` 覆写这三个处理器）。自带窗口的宿主由
`detail::tree_window_t` 完成转发，挂到已有窗口时由那个窗口子类自己转发。它们不是过滤器，也就没有安装顺序可仲裁。

### 宿主是组合，不是窗口

`widget_world_t` **不是窗口**：它继承 `world_t`（内容列表、输入会话与焦点都在基类里），另行持有一个
`gui::window_t`（`_owned_window` 拥有，或借用调用方的）和 widget 树特有的 retained 优化——树根损伤写成
窗口的 `pending_damage`、滚动走窗口像素快路径、根的最小尺寸喂给窗口最小尺寸。两个构造对应两种接线方式：

| 构造 | 谁提供窗口 | 五处转发由谁完成 |
|---|---|---|
| `widget_world_t(title, size)` | 宿主自己建（`_owned_window`，内部 `detail::tree_window_t : gui::window_t`） | 那个适配器窗口：`paint_event` / `input_step` 直接调世界，生命周期事件 `send_event(world, event)` |
| `widget_world_t(gui::window_t&)` | 调用方，宿主不拥有它 | **调用方的窗口子类**：转发 `paint_event` / `input_step`，并把生命周期事件派发给世界的 `event()` |

窗口 API（`show` / `hide` / `present` / `close` / `size` / `pending_damage` / `presented_region` /
`painted_frame_count` / `scroll` / `save_screenshot` / `save_painted_frame` / `input_state` …）**不在宿主上
重复一层**：一律经 `window()` 取到被组合的窗口；`window()` 是唯一出口，宿主自己不转发任何一条。

内容根：`set_root_widget()` 是窗口宿主的唯一替换入口——先清空旧内容（旧根被销毁），再把新根作为唯一的
顶层 item `add_item()` 进列表、把世界设为它的请求接收者、并把根的几何铺满窗口的 `size()`；
`root_widget()` 读回 `item_at(0)`（非 widget 的顶层 item 不报出）。

**世界的内容是一个有序列表**（`world_t` 自身就是容器）：`add_item()` 把 item 追加为顶层最上层（已有父
对象的先摘下）、`remove_item()` 只摘除不删除、`clear_items()` 清空列表、`item_count()` / `item_at()`
查询；列表顺序 = 绘制顺序 = 命中的逆序（后加的在上面）。世界是这些顶层 item 的对象父并拥有它们，
`item_t::world()` 报出所属世界（由父侧挂接钩子维护）。窗口宿主把列表收敛为一个 widget 根（见上）。

判据：**不使用 `widget_world_t` 时，`gui::window_t` 单独就能 show / 画 / 收键鼠 / 存图**——
`examples/hello_gui` 就是直接继承 `gui::window_t` 的；`examples/game_demo` 则把 `world_t` 挂到自己写的
窗口适配器上：`paint_event` / `input_step` 直接转发，`resize_event` 用 `send_event` 派发给世界，由世界覆写的
`resize_event()` 铺满顶层 item（世界不组合窗口，也不做布局）。

## 1. item：树上的节点

`item_t` 是这一层的根：它继承 `object_t`（于是有属性、信号与运行时类型），并加入"视觉节点"的契约。
层级是 `item_t` → `item2d_t`（矩形放置、尺寸协商、2D 命中）→ `{ widget_t, im_host_t }`；`item_t` 也可
直接派生出非 2D 的维度。**`world_t` 不是 item**：它是纯 `object_t` 容器，顶层 item 的对象父是它、item
父链到它就结束。

| 契约 | 内容 |
|---|---|
| 坐标 | `geometry()` 相对**父 item**；`rect()` 是同一矩形在自身坐标下的 `{0,0,w,h}`；`map_to_global()` / `map_from_global()` 沿父链换算 |
| 绘制 | `paint_event(paint_event_t*)`，painter 已平移到本 item 并裁剪到 `rect()`；**非 const**（允许更新缓存）。绘制始终相对 `device_t`（设备空间），不携带、也不知道任何 camera |
| 命中 | `hit(const ray_t&) -> item_t*`，ray 在**本 item 坐标**；不拥有任何点的 item 返回 `nullptr`，由容器负责遍历 |
| 输入 | `device_event(device_event_t*)`（设备平面的指针）与 `input_event(input_event_t*)`（无平面的键/文本/滚轮）；处理器用事件的 `accept()` 回答是否消费该步 |
| 可见/启用 | `visible()` / `enabled()`（反射属性 `visible` / `enabled`）；`is_visible_in_window()` 沿父链回答"是否真的看得见" |
| 尺寸 | 见第 4 节 |
| 焦点 | 见第 3 节 |

`is_item()` 是遍历用的标记（一个节点是不是 item），`is_item2d()` 把遍历收窄到 2D 维度，`is_widget()`
只用于**类型检查**（"它是不是 `ui::widget_t`"），不要拿它做遍历判断。

状态变化同步成事件：item 的状态 setter（`visible` / `enabled` / `geometry` 等）在栈上
构造对应的 `ui_event_t`，用 `core_application::send_event()` 同步派发给本对象，接收者的 `event()` 调用
对应处理器；没有延迟步骤、没有队列。`focus_policy` 没有对应事件：它发属性信号，并在新策略不可聚焦时
走 `set_focused(false)` 请求。控件画出来的焦点环与 hover 是例外：它们由权威派发的事件处理器写入
（见第 3 节），不是发布者。

## 2. 两种 item 宿主

（窗口级的三个角色见第 0 节；这里说的是**树内**的两种宿主。）

| | `widget_t`（保留式） | `im_host_t`（即时式） |
|---|---|---|
| 是什么 | 带属性/信号、子项与布局的 item | 叶子 item，一个"每帧重新生成内容"的区域 |
| 子项 | `item_t` 树，由布局摆放 | 不构成父树的 item 子项；行/控件由 frame handler 现建现用 |
| 绘制 | 遍历子树 | 每帧调一次 handler，控件在其中被驱动并绘制 |
| 输入 | 由 `world_t` 的输入会话按命中/焦点投递 | 由宿主把本帧的交互批次攒起来，逐控件重放 |

**一套控件代码服务两者**，靠三条契约：

1. 每个持久状态都有 setter（`set_checked` / `set_value` / `set_text` …），所以调用方可以自己保存值、
   每帧灌进控件，控件不假定自己跨帧存活；
2. **USER 属性就是该类对 `control()` 的那个值**：可写时它同时就是持久状态（宿主据此快照/恢复），只读时它是命令结果；
3. 状态变化必须请求重绘：控件的 setter 与交互路径经 `widget_t::notify_repaint()` 记录脏区并投递
   `update_request_event_t`（`update()` / `update(rect)` 是同一入口）；即时宿主另有 `request_frame()` 把
   收集到输入的那一趟排上帧。

对句柄：`im_host_t::control(type, name)` 按名字找或建一个控件、重放本帧批次、绘制、返回它的 USER 属性；
`widget(type, name)` 只拿控件不驱动。类型没有 USER 属性时 `control()` 返回**有效的 void any_t**，
真失败（名字为空、类型未知、不是 widget）返回**默认构造的无效 any_t** 并记一条 Warning。

## 3. 焦点与 hover

**焦点属于世界。** `world_t` 持有会话的焦点游标（默认策略：单焦点），只有它提供管理侧的
`world_t::set_focus(item_t*, bool focused = true)`：校验可聚焦与归属，旧焦点先收 `focused_event_t(false)`、
新焦点再收 `focused_event_t(true)`；`nullptr` 清空，对非当前焦点项的清空是 no-op。请求侧是
`item_t::set_focused(bool)`：它就是向 `item_t::world()` 要 `set_focus(this, focused)`，没有世界时是文档化
的 no-op；反射属性 `focused` 写的就是这条命令，没有绕开权威的后门。

Tab 与点击聚焦也由世界完成：`focus_next()` / `focus_previous()` 沿深度优先的可聚焦 item 链移动（回绕）；
按下时只有 `CLICK_FOCUS` / `STRONG_FOCUS` 的 item 会先聚焦、再收本步 `device_event_t`，所以控件在同一帧
就能看到 `focused()`。可聚焦判定 `is_focusable()` = 在窗口内可见 + 使能 + 不是 `NO_FOCUS`。

| 焦点策略 | 语义 |
|---|---|
| `NO_FOCUS` | 永不获得焦点（默认） |
| `CLICK_FOCUS` | 内部按下时聚焦；也可被 Tab 到达 |
| `TAB_FOCUS` | 只能被 Tab 到达，按下不聚焦 |
| `STRONG_FOCUS` | 按下与 Tab 都行（可交互控件的默认） |

**视觉副本在 `widget_t`**：`focused` / `hovered` 是控件画焦点环、hover 反馈用的呈现状态，由世界派发的
`focused_event_t` / `hovered_event_t` 写入；`item_t` 本身不存焦点标志（非 widget 的焦点站，如
`im_host_t`，只在事件里反应）。hover 同样只有一个维护者：世界按指针位置向进出的 item 派发
`hovered_event_t`，`widget_t` 拒绝禁用或窗口内不可见时的 hover。

按下与指针归属**不是** item 状态：`device_event_t` 已经携带按下/抬起边沿，需要"按下外观"的控件自己从
消费到的那一步派生。每个输入会话各自持有自己的投递游标——世界是 `world_t::mouse_target()`，即时宿主是
`im_host_t::captured_control()`——不把它镜像成 item 状态。窗口失焦或指针离开客户区时，窗口把
`focus_out_event_t` / `leave_event_t` 派发到世界：`world_t::focus_out_event()` / `leave_event()`
（`widget_world_t` 覆写）调用 **protected** 的 `world_t::clear_input_state()`，把游标与 hover 一起清掉；
`widget_world_t` 的清完还会把树根 damage 作为窗口的 pending damage 再排一帧。

嵌套世界（`world_view_t`）有两级焦点：外层世界的焦点是视图项本身，内层世界的焦点由内层世界自己管。

## 4. 布局与尺寸

一个 item 把尺寸说两遍，两者绝不混用：

- `size_hint()` / `minimum_size_hint()` 是**内容意见**：实现只读自己的内容，**不得**读硬约束；
- `minimum_size()` / `maximum_size()` 是调用方装的**硬约束**；`set_fixed_size()` 没有第三个真相，
  它就是"两者相等"。

布局只问三个有效值：

```
effective_size_hint()    = clamp(max(size_hint, minimum_size_hint), minimum_size, maximum_size)
effective_minimum_size() = 按策略取地板（FIXED 取 max(size_hint, minimum_size_hint)；PREFERRED / EXPANDING 到 minimum_size_hint）
effective_maximum_size() = maximum_size()
```

分配规则：空间富余时按 `EXPANDING` 与 `stretch` 分配、触 `maximum` 封顶后再分；空间不足时在
`hint` 与地板之间按余量比例削减；**连地板之和都放不下时，按 Qt 的做法"从最大的开始砍"**，结果精确
适配父矩形（允许舍入误差），不溢出。

容器（`group_box_t` / `tab_widget_t` / `scroll_view_t`）与 `layout_t::minimum_size()` 都用这三件套
聚合子项，所以"子项设了 min/max，容器不认"不会发生。

**对齐**（`item2d_t::set_alignment`，Qt 的 `QLayoutItem::alignment`）：**没有对齐位就是填满格子**（默认）。
两轴独立：只设水平位时垂直仍填满。多个同轴位同时设置时按 Qt 的解析顺序
（水平 `RIGHT` > `LEFT` > `HCENTER`，垂直 `BOTTOM` > `TOP` > `VCENTER`）。

对齐在两条轴上的表现不同，这一点与 Qt 一致：

- **box 的交叉轴与 grid 的 cell** 有多余空间 → 子项按对齐位**移动**（居中、贴右、贴底…）；
- **box 的主轴**格子就是解出来的槽、没有余量 → 带对齐位的子项分配上限被压到 `size_hint()`，并且不再
  参与该轴的扩张。所以主轴上的对齐位改变的是**尺寸**（不再填满），不是位置。

## 5. 控件

建模只有一条规则：**USER 属性是 `control()` 返回的那个值；当它可写时，它同时就是该控件的持久状态**。即时宿主的
状态仓库直接读/写可写的 USER 属性来跨趟保存，不需要额外标记，也没有 per-control 的白名单。

| 控件 | USER 属性 | 状态 | 说明 |
|---|---|---|---|
| `push_button_t` | `clicked` | —（只读，命令结果） | 背景 + 边框 + 居中文字；按下/悬停反馈 |
| `check_box_t` | `checked` | `checked` | 指示器 + 文字；空格或点击翻转 |
| `radio_button_t` | `checked` | `checked` | 同父自动互斥；`radio_group_t` 可跨父分组 |
| `slider_t` | `value` | `value` | 水平/垂直；拖动、方向键、翻页键、Home/End |
| `scroll_bar_t` | `value` | `value` | 手柄拖动、槽内翻页、键盘 |
| `line_edit_t` | `text` | `text` | 光标/选区/密码模式/只读；每次输入的非控制码点全部接受（字体只决定画不画得出来） |
| `label_t` | — | —（文字是配置） | 文字与对齐；不可聚焦 |
| `progress_bar_t` | — | —（无 USER；值经 `set_value()` 配置） | 只读进度 |
| `scroll_view_t` | — | — | 单内容 item + 两根滚动条；滚轮/键盘/快路径 |
| `group_box_t` | — | — | 边框 + 标题 + 内容区 |
| `tab_widget_t` | — | — | 页签条自绘；只有当前页可见 |
| `list_view_t` | — | — | 单列行视图，见第 7 节 |
| `table_view_t` | — | — | 固定列宽 + 表头带 + 当前单元格；选择按行 |
| `tree_view_t` | — | — | 可见节点展平成行；展开器；按模型身份记住展开状态 |

没有 USER 属性的控件在即时宿主里只能经 `widget()` 配置，`control()` 对它们返回 void any_t。

## 6. 样式

控件不写死颜色与度量。样式由 `style_t` 的虚函数提供：两个度量/绘制入口，外加一个字符：

```cpp
int  pixel_metric(pixel_metric_enum) const;                       // 内边距、边框宽、行高、条厚…
void draw_control(control_element_enum, painter_t&, rect_t,
                  const control_state_t&) const;                  // 背景、指示器、槽、手柄、文字…
char password_character() const;                                  // 密码框占位字符（默认 '*'）
```

`control_state_t` 携带 `enabled / hovered / pressed / focused / checked / text`。默认实现是
`default_style()` 返回的全进程唯一实例；控件一律经 `default_style()` 取样式，没有按控件安装另一个
`style_t` 实例的入口。

## 7. 脏区域、绘制与列表

绘制是**局部**的：`widget_t::update()` / `update(rect)` 把矩形映射到窗口坐标并并进该 widget 与**所有
widget 祖先**；没有脏区就**不绘制、不 flush、不 present**。

**脏区域作为数据往下传**（Qt 的做法）：`paint_event_t` 携带"本 item 坐标下的脏区域"，每个 item 只收到与
自己矩形求交后的那块；**声明 `opaque` 的子项会从父的剩余区域里被减掉**，完全被遮挡的子树**根本不被访问**。
`opaque` 是调用方作出的承诺（`item2d_t::opaque()` / `set_opaque()`：本 item 用不透明像素填满整个矩形），
只有真的整块覆盖才能声明，否则被盖掉的兄弟项会露出清屏底色。

**执行方式按后端能力选**：区域只有一个矩形时直接交给后端裁剪（最常见的情况，零额外开销）；区域有多个
矩形且引擎声明 `engine_feature_flag::CLIP_REGION` 能力时，后端一趟画完；否则**调用方按矩形拆分**，逐矩形
一趟。SDL 的渲染器只有单矩形裁剪（`SDL_SetRenderClipRect`），所以它不声明该能力。

**呈现必须覆盖整个后备表面**：窗口 target 不是持久表面（flip 模型下帧 N 的 buffer 里是帧 N−2 的画面），
只贴脏区会让其余像素停在一帧之前。

滚动分三层，各自只做一件事：

| 类型 | 职责 |
|---|---|
| `viewport_t` | **取景器**：把给定 item 的某个区域（`source_rect()`）画到自己的某个位置（`destination_rect()`）。不建滚动条、没有偏移，也不需要继承——设好内容与两个矩形就能直接用 |
| `scroll_view_t` | **滚动层**：自己创建两根滚动条，拥有偏移与范围；"滚动"就是改 `source_rect()`，**内容 item 的几何不变** |
| `abstract_item_view_t` 及其子类 | 模型、选择、当前行、键盘；行由一个内部的**内容 item** 绘制（表格的表头是画在内容之上的子控件） |

两个矩形要分清：

| 名字 | 是什么 |
|---|---|
| `body_rect()` | 视口自己的绘制区：`rect()` 扣掉滚动条占位 |
| `destination_rect()` | 内容落到的位置（默认 `body_rect()`；表格会扣掉表头带） |
| 可拷贝区（`scroll_view_t::copiable_rect()`，私有） | 快路径允许搬运的像素：`destination_rect()` 再扣掉本类画在 widget 外缘的框线 |

快路径只可以**拷贝**可拷贝区；框线、表头这些装饰**不随内容移动**：`scroll_view_t` 每次滚动先
`damage_decoration()` 把框线带标脏、在固定位置重画，子类（表格的表头）随自己的绘制路径重画。
`copiable_rect()` 与"哪几条边有框线"的判断在同一个类里，装饰与可拷贝像素不会各算一套。

滚动走快路径：容器 `notify_scroll(rect, dx, dy)` 请求位移已画好的像素并只重画露出的条带。
**位移矩形内的 pending damage 必须随像素一起平移**——否则两个位移之间挂起的脏区会落在旧坐标上。

`abstract_item_view_t` 是自绘的行视图基类：行是**数据**（`item_model_t` 的 `data(row, role)` /
`data(index, role)`），不为每行建 item；可见行区间由 `偏移 / row_height()` 算出，所以 `data()` 的调用次数
只与视口有关；选择、当前行、滚动偏移都在视图 item 上。模型的通知分别标脏对应行（`data_changed`）、重建
行网格与滚动范围（`rows_inserted` / `rows_removed`）、或整体重置（`model_reset`）。`list_view_t`（单列）、
`table_view_t`（固定列宽 + 表头带 + 当前单元格）与 `tree_view_t`（把展开节点展平成行）只回答"一行长
什么样"和内容宽度，其余都在基类里。

## 8. 文字：描述 → 解析 → 度量 → 整形 → 光栅化

文字是五层，每层只回答一个问题；**内置字面是回退链的最后一环，也是测试确定性的来源**。

| 层 | 谁 | 回答什么 |
|---|---|---|
| 描述 | `gui::font_t` | "我要哪个家族、多大像素"。空家族 = 数据库默认家族，像素 0 = 该家族的默认大小；它是纯值类型，没有字形 |
| 解析 | `gui::font_database_t` | "这个描述对应哪个引擎"。进程级单例，缓存 `(家族, 像素) → engine`；默认家族 = 系统 UI 面（`lfMessageFont`），拿不到就是内置。**`engine_for()` 是 `noexcept`：解析失败一律回答内置**，所以文字不会因为缺字体而消失 |
| 度量 | `gui::font_engine_t` | "ascent/descent/leading、这个码点的 advance、这个字形的 8bpp 蒙版"。`glyph_index()` 把码点映射成字形索引，`glyph_bitmap()` 取蒙版；`detail::fallback_font_engine_t` 按 `[请求家族, 系统家族, 内置]` 顺序逐字符问（重复的家族跳过），命中即用，并把"第几个子引擎"编进字形索引 |
| 整形 | `gui::text_layout_t` | "这段 UTF-8 排成哪些字形、笔位在哪"。一次解码（`utf8.h`）得到**码点**，逐码点问引擎要字形，按引擎分段产出 `glyph_run_t`，并给出 extent |
| 光栅化 | `paint_engine_t::draw_glyphs` | "把这些字形画出来"。SDL 后端按 `(engine, glyph)` 缓存纹理（上限 1024 张，到顶整批清空，不做 LRU）；各引擎的 `glyph_bitmap()` 把自己源格式（内置位图表、GDI 的 4bpp 灰度）统一铺成 8bpp |

三条不变量：

- **一个码点 = 一个字形 = 一次 advance**（不是一字节）：`"中"` 是 3 字节、1 格。
- **字形索引必须有引擎**：`glyph_run_t` 带 `engine` 指针，索引 0 是该引擎的缺字框。
- **确定性靠钉住**：测试与截图哈希在创建任何控件之前调 `gui::pin_builtin_font_family()`，把默认家族切回内置字面；系统字体只用于语义验证（`ui_demo --screenshot-font`）。

## 9. 边界

- 没有 delegate、没有单元格编辑、没有可变行高；表格与树是自绘的行视图（`table_view_t` /
  `tree_view_t`），不是通用的模型/委托框架；
- 对齐只影响"摆放"与主轴上的"分配上限"：交叉轴与 grid 移动位置，主轴把上限压到 `size_hint()`；没有
  RTL / 布局方向；
- 内置位图字体只有 ASCII 32–126 的字形（非 ASCII 能存能排版，但画成缺字框）；系统字体后端有真实字形，中文可以显示，但**一行里不同引擎的字形按主引擎的基线对齐**，没有逐字形的垂直边距（垂直偏移由引擎烘进蒙版；水平由 `glyph_bitmap_t::bearing_x` 提供）；`line_edit_t` 接受每一次输入的非控制码点，画不画得出来由字体决定；
- 字形的**水平**边距由引擎填进 `glyph_bitmap_t::bearing_x`，渲染时加在笔位上（`pen.x() + bearing_x`）；**垂直**偏移不进字段——引擎已经把它烘进蒙版（蒙版覆盖整个行盒），所以渲染器把蒙版放在 `pen.y - engine->ascent()` 即可。行盒的高度取引擎的 `ascent() + descent() + leading()`（`text_layout_t::line_height()`），**不是** `font_t::glyph_height()`（那是内置 5×7 字面的常量，用它在系统字面上会基线偏低、字形被控件下边缘切掉）；
- 绘制没有独立的对象：`paint_event_t` 就是沿 item 树派发的绘制事件——`widget_t` 先画自己那块
  （`paint_event()`），再由 `paint_item_children()` 按裁剪与遮挡把事件发给子项。**帧决定趟数、清屏和裁剪**
  （`window_t::draw_frame`），平台半边从不参与这个决定，`ui` 层也不认识引擎能力、不清屏——它只回答"给我区域，我画我这一块"。
  **不持有输入**：会话属于世界。窗口维护 `gui::input_state_t`，把换算后的 `interaction_t` 经 `input_step()`
  交给宿主的 `dispatch_input()`，世界再拆成 `device_event_t` / `input_event_t` 并路由。

# win32pp 架构文档

本文档说明 `win32pp` 的分层目录约束、核心语法核、编译期层级系统、系统资源组合模型、Win32 消息静态路由机制，以及多后端图形管线的设计原理。

---

## 0. 分层架构与目录排布约束

为保证项目长期演进时不退化为难以维护的巨型头文件，`include/win32pp/` 采用 **严格单向依赖的五层架构**，且 `#ifdef _WIN32` 平台边界与目录分层完全对齐：

```text
L5  ui/                 声明式窗口布局、视图树、区域事件分发与前后端状态绑定（规划中）
        │
        ├────────────────────┐
        ▼                    ▼
L4  graphics/            input/             同级解耦：渲染后端与输入系统互不依赖
    ├── d2d/ (快速预览)   ├── pointer.hpp
    └── vulkan/ (规划)    └── mouse/keyboard/ime (规划)
        │                    │
        └─────────┬──────────┘
                  ▼
L3            window/                       HWND 窗口宿主（dispatcher、window、config、events 与 features/）
                  │
                  ▼
L2              sys/                        Windows OS 基础层（零 HWND 依赖：com_ptr、ref、handle/IO、clock...）
                  │
                  ▼
L1             core/                        100% 纯 C++20、零 Windows 头文件（layered、level）
```

### 硬性维护约束

1. **严格单向依赖（禁止向上或循环 `#include`）**
   - `L1 core/` 100% 纯 C++20，零 Windows 头文件，可独立跨平台编译；
   - `L2 sys/` 封装不依赖 `HWND` 的 Windows OS 原语（COM 智能指针、侵入式引用计数、内核 `HANDLE` 与可组合 IO/Waitable 描述符、高精度时钟等）；
   - `L3 window/` 仅依赖 `core/`、`sys/` 及同层 `window/`；可通过 `ref_ptr<T>` + `use_ref<Tag>` 以引用语义挂接 `sys/` 资源；
   - `L4 input/` 与 `L4 graphics/` 仅依赖 `core/`、`sys/` 和 `window/`，**两者同级且互相独立**；
   - `L5 ui/` 负责串联布局、输入、渲染与后端业务状态，可依赖 L1–L4；
   - 跨层协作统一通过 `core/level.hpp` 的 `has_level<Base, Tag>` / `get_level<Tag>()` 在编译期完成。
2. **一文件一职责**
   - 头文件按领域能力划分，禁止出现按“年代”或“杂项”聚合的文件（如 `modern.hpp`、`utils.hpp`）。
3. **重型图形后端按需引入**
   - `win32pp.hpp` 仅聚合轻量基础层（`core/` + `sys/` + `window/` + `input/`），不默认包含 Direct2D 或未来的 Vulkan 头文件；
   - 图形后端通过独立入口头文件（`win32pp/graphics/d2d.hpp`、未来 `win32pp/graphics/vulkan.hpp`）及对应 CMake 目标（`win32pp::d2d`、未来 `win32pp::vulkan`）按需接入。

---

## 1. 语法核：`layered` 与 `apply_each`

文件：`include/win32pp/core/layered.hpp`

### 1.1 继承展开方向

用户声明组合对象时，书写顺序为**从基类（顶）到派生类（底）**：

```cpp
win32pp::layered obj{ top{}, mid{}, bottom{} };
```

期望的继承关系是：

```text
default_base (或指定 Base)
    ▲
  top::apply
    ▲
  mid::apply
    ▲
 bottom::apply
    ▲
layered<Base, top, mid, bottom>
```

由于 `apply_each<T, Ts...>` 采用头递归定义：

```cpp
template<typename T, typename... Ts>
struct apply_each<T, Ts...>
    : apply_one<T>::template apply<apply_each<Ts...>> {};
```

左边元素 `T` 会包裹在右边 `Ts...` 之外。因此 `layered` 通过 `reverse_to_apply_each`（直接以 `apply_each<Acc...>` 作为累加器，无中转类型列表）将 `redirect_to<Base>, Ts...` 反转后再展开：

```text
reverse(redirect_to<Base>, top, mid, bottom)
  => apply_each<bottom, mid, top, redirect_to<Base>>
```

由此保证：
- **构造顺序**：`Base -> top -> mid -> bottom`（与参数从左到右一致）；
- **析构顺序**：`bottom -> mid -> top -> Base`；
- **覆写顺序**：后面的层覆盖前面的层，可通过 `Base::xxx()` 显式调用上层。

### 1.2 `redirect_to<T>` 与自定义基类（Head）

`redirect_to<T>::apply<Base>` 直接继承 `T` 而不继承 `Base`，起到**截断继承链**的作用：

```cpp
template<typename T>
struct redirect_to {
    template<typename Base>
    struct apply : T {
        using T::T;
    };
};
```

`layered<Base = default_base, Ts...>` 配合两条 CTAD 推导指引：
- `layered{ a, b }` 推导为 `layered<default_base, A, B>`；
- `layered{ redirect_to<window_base>{}, a, b }` 推导为 `layered<window_base, A, B>`；
- 也可显式指定模板参数：`layered<window_base, A, B>{ a, b }`。

### 1.3 构造参数游标（`arg_cursor`）

为避免每个 `descriptor::apply` 编写复杂的变参转发构造，`layered` 将实参打包为轻量引用元组 `(redirect_to<Base>{}, ts...)`，并从末尾下标 `sizeof...(Ts)` 递减传递 `arg_cursor<I, Tuple>`。

`apply_each<T, Ts...>` 通过 4 个互斥 C++20 Concept 自动匹配每层的构造形态：
1. `stateful_layer`：`applied_t(cur.next(), cur.current())` —— 普通有状态层；
2. `passthrough_layer`：`applied_t(cur.next())` —— 无状态层（只需写 `using Base::Base;`）；
3. `stateful_head`：`applied_t(cur.current())` —— 不继承 `Base` 的截断式有状态基类；
4. `default_head`：`applied_t()` —— 不继承 `Base` 的默认构造基类（如 `redirect_to<T>`）。

`cur.current()` 通过 `std::forward<std::tuple_element_t<I, Tuple>>(std::get<I>(args))` 保留右值引用语义，完整支持 move-only descriptor（如含 `std::unique_ptr`）。

---

## 2. 编译期层级系统：`level`

文件：`include/win32pp/core/level.hpp`

### 2.1 设计目标与使用原则（非默认选项）

> **使用原则**：`open_level` **不是默认选项**，仅当**下层需要在编译期感知上层并据此选择不同 `apply` 策略、或需要穿透同名遮蔽/访问多层同名实例**时才开启。普通能力或类型标记（例如 `sys/handle.hpp` 中 `Closer` 本身即可作为 `using closer_type = Closer;` 配合 C++20 `concept` 约束）应直接继承 `Base`，避免无谓增加模板层级。

核心适用场景：

在静态组合链中，下层 `descriptor` 经常需要：
1. **能力检测**：判断上层是否启用了某能力（如 `d2d_surface` 检测 `dpi_aware` 与 `dwm_backdrop`）；
2. **依赖/互斥约束**：在编译期拒绝错误层序（如 `on_render` 要求上层存在 `d2d_surface`）；
3. **跨层精准寻址**：即使中间隔着多个层或存在同名函数遮蔽，也能零开销拿到特定 `(Tag, Level)` 层的引用。

### 2.2 `invalid_t` 与递归查询

- `invalid_t` 表示“上层未打开该 Tag”：
  - `invalid == invalid` 为 `true`，`invalid == any_integral` 恒为 `false`；
  - 必要时可隐式转换为整型哨兵值 `std::numeric_limits<T>::max()`。
- `open_level_base<Base, Tag>` 提供：
  - `level_of<T>()`：若 `T == Tag`，在 `Base` 已有有效层级时返回 `Base::level_of<T>() + 1`，否则返回 `0`；若 `T != Tag`，向 `Base::level_of<T>()` 透传查询，避免不同 Tag 穿插时丢失计数。
  - `has_level<T, Tag>`：检查 `level_of<Tag>()` 是否存在且非 `invalid_t`。
  - `level_count_v<T, Tag>`：返回某 Tag 在链中出现的次数（`0, 1, 2...`）。
  - `get_level<Tag, N>()` 托管在 `apply_each`（位于 `core/layered.hpp`）中：由于 `apply_each<T, Ts...>` 天然是 `T::apply<prev_t>` 的直接派生节点，因此 `open_level_base<Base, Tag>` **无需 CRTP `Derived` 参数**，只需暴露 `level_of<T>()`，由 `apply_each::get_level` 编译期递归定位并返回对应 `applied_tget_level<T, N>()`（默认 `N = level_of<T>()` 取最近一层）：编译期递归定位到对应层，并在指定 `Derived` 时静态向下转型为 `Derived&` / `const Derived&`。`。

---

## 3. 系统资源层（`sys/`）与引用绑定语义

文件：`include/win32pp/sys/com_ptr.hpp`、`ref.hpp`、`handle.hpp`、`clock.hpp`

- **同类组合语义**：`handle_base` 作为 `layered` 根基类，可与 `waitable`、`io_readable`、`io_writable`、`io_seekable`、`ref_counted` 等 descriptor 静态拼接，无需虚函数即可组合出具备特定 IO/同步能力的内核对象。
- **引用共享（`ref_ptr<T>` 与 `use_ref<Tag>`）**：与 `com_ptr<T>` 相同的侵入式引用计数模型（无额外控制块分配，不要求虚析构函数）。窗口（`window/`）可通过 `use_ref<MyTag>(sys_obj_ref)` 持有对 `sys/` 资源的轻量引用，并在任意下层通过 `get_level<MyTag>().resource()` 零开销访问。
- **独立计时器（`qpc_clock`）**：基于 `QueryPerformanceCounter` 的无窗口高精度时钟，可直接用于高刷渲染循环或后台逻辑。

---

## 4. Win32 静态消息路由与过程型 Descriptor

文件：`include/win32pp/window/dispatcher.hpp`、`window.hpp`、`config.hpp`、`events.hpp`、`features/{dpi,dwm,borderless}.hpp`、`input/pointer.hpp`

### 4.1 零虚函数 `WndProc` 桥接

- `win32pp::create(Self& self)` 根据最派生类型 `Self` 自动注册每类型唯一的 `WNDCLASSEXW`，绑定到 `detail::static_wnd_proc<Self>`。
- `WM_NCCREATE` 阶段从 `CREATESTRUCTW::lpCreateParams` 取出 `Self*`，存入 `GWLP_USERDATA` 并 `attach_hwnd(hwnd)`；`WM_NCDESTROY` 阶段清理并 `detach_hwnd()`。
- `window_base` 禁用拷贝与移动，防止对象地址变更导致 `GWLP_USERDATA` 悬垂。
- 因为调用目标 `Self` 在编译期已知，编译器可将整条 `on_message` 调用链内联展平，无虚表间接跳转开销。

### 4.2 消息冒泡协议（`msg_result`）

```cpp
using msg_result = std::optional<::LRESULT>;
```

- 返回有效 `LRESULT`：表示已拦截处理，直接返回给 Win32；
- 返回 `std::nullopt`：表示未处理，继续向上层 `Base::on_message(m)` 冒泡，最终由 `::DefWindowProcW` 兜底。
- **过程型观察者约定**：像 `window_config`、`dpi_aware`、`pointer_tracker` 等状态同步层，只观察并更新自身状态，随后始终 `return next(m);` / `Base::on_message(m);` 不吞噬消息。

### 4.3 创建参数收集协议

`create()` 创建默认 `create_params p{};` 后调用 `self.configure_create(p);`。每层先调用 `Base::configure_create(p)` 再覆写自己负责的字段，保证**后声明的层覆盖先声明的层**。

---

## 5. 图形后端管线：Direct2D 1.1+ 与高刷渲染循环

文件：`include/win32pp/graphics/d2d.hpp`、`include/win32pp/graphics/d2d/surface.hpp`、`include/win32pp/window/window.hpp`

### 5.1 基于 `level` 的编译期管线切换

`d2d_surface` 作为快速预览与现代 2D/文本渲染后端，在编译期自动根据上层能力选择最优渲染路径：

| 上层组合 | SwapChain 类型 | Alpha 模式 | DirectComposition |
| :--- | :--- | :--- | :--- |
| 包含 `dwm_backdrop` (`has_level<Base, backdrop_tag>`) | `CreateSwapChainForComposition` | `DXGI_ALPHA_MODE_PREMULTIPLIED` | 自动启用（支持透出 Mica/Acrylic） |
| 不包含 `dwm_backdrop` | `CreateSwapChainForHwnd` | `DXGI_ALPHA_MODE_IGNORE` | 跳过（零额外开销） |

- 设备创建优先 `D3D_DRIVER_TYPE_HARDWARE`，在无硬件 GPU 环境（如 CI / 虚拟机）自动平滑回退 `D3D_DRIVER_TYPE_WARP`。
- 若上层包含 `dpi_aware`（`has_level<Base, dpi_tag>`），自动通过 `get_level<dpi_tag>()` 获取并同步 `ID2D1DeviceContext::SetDpi`。
- 未来接入 Vulkan（`graphics/vulkan/`）时，将遵循相同的模式：通过 `window_base` 获取 `HWND` 并监听 `WM_SIZE` / `WM_DESTROY`，通过独立入口 `win32pp/graphics/vulkan.hpp` 与 `win32pp::vulkan` CMake 目标按需引入。

### 5.2 高刷新率 VSync 渲染循环

- 传统 `WM_TIMER` 受限于 Windows 15.625ms 时钟粒度（上限 ~64Hz）。
- `d2d_surface` 启用 `DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT`（`SetMaximumFrameLatency(1)`），搭配 `run_render_loop`（`PeekMessageW` 非阻塞排空消息 + `draw_now(1)`），由 DXGI 原生垂直同步精准对齐显示器刷新率（60 / 120 / 144 / 165 / 240+ Hz）。
- 窗口最小化时可通过 `::IsIconic(hwnd)` + `::WaitMessage()` 休眠，避免空转耗电。

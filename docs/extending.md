# win32pp 开发与扩展指南

本文档面向希望编写自定义 `descriptor`、接入外部类型或扩展新窗口/图形能力的开发者。

---

## 1. 编写自定义 Descriptor

### 1.1 无状态 Descriptor

若不需要构造参数，只需在 `apply<Base>` 中写入 `using Base::Base;` 即可自动透传整条链的构造参数：

```cpp
struct my_stateless_layer {
    template<typename Base>
    struct apply : Base {
        using Base::Base;

        win32pp::msg_result on_message(const win32pp::message& m) {
            if (m.msg == WM_KEYDOWN && m.wparam == VK_ESCAPE) {
                ::PostMessageW(m.hwnd, WM_CLOSE, 0, 0);
                return ::LRESULT{ 0 };
            }
            return Base::on_message(m);
        }
    };
};
```

### 1.2 有状态 Descriptor

有状态 descriptor 将配置数据作为结构体成员，并在 `apply<Base>` 中提供两参构造函数 `apply(auto&& base, my_desc d)`：

```cpp
struct min_window_size {
    int min_w = 320;
    int min_h = 200;

    template<typename Base>
    struct apply : Base {
        int min_w_;
        int min_h_;

        apply(auto&& base, min_window_size d)
            : Base(std::forward<decltype(base)>(base))
            , min_w_(d.min_w)
            , min_h_(d.min_h) {}

        win32pp::msg_result on_message(const win32pp::message& m) {
            if (m.msg == WM_GETMINMAXINFO) {
                auto* info = reinterpret_cast<::MINMAXINFO*>(m.lparam);
                info->ptMinTrackSize.x = min_w_;
                info->ptMinTrackSize.y = min_h_;
                return ::LRESULT{ 0 };
            }
            return Base::on_message(m);
        }
    };
};
```

> **提示**：构造参数支持 move-only 类型（例如成员包含 `std::unique_ptr` 或捕获了不可拷贝对象的 lambda），在 `apply` 构造函数中用 `std::move(d.xxx)` 接管即可。

---

## 2. 编写过程型 Descriptor（推荐范式）

在 `win32pp` 中，鼓励将**完整的生命周期过程**封装进单个 descriptor，而不是仅填写创建结构体：

1. **创建期**：重写 `configure_create(create_params& p)`（先调 `Base::configure_create(p)`）；
2. **运行期同步**：在 `on_message` 中监听对应 Win32 事件更新内部状态，并**继续转发 `return Base::on_message(m);`**；
3. **对外操作接口**：提供符合现代 C++ 风格的成员函数（如 `set_size`、`title`），在 `this->hwnd()` 有效时同步调用 Win32 API。

---

## 3. 使用 `level` 实现跨层协作与依赖约束

> **何时需要开 `level`**：`open_level` 并非所有 descriptor 的标配，仅在**下层需要感知上层以切换编译期行为，或需要穿透同名遮蔽/访问多层同名实例**时才使用。简单的类型/属性约束优先用 `using` 类型别名 + C++20 `concept`。

### 3.1 声明能力标签（供下层感知与寻址，无需 CRTP）

继承 `open_level_base<Base, MyTag>` 即可自动注册层级，并允许任意下层通过 `get_level<MyTag>()` 穿透遮蔽直接调用你的方法：

```cpp
struct theme_tag {};

struct app_theme {
    bool dark = true;

    template<typename Base>
    struct apply : win32pp::open_level_base<Base, theme_tag> {
        using base_t = win32pp::open_level_base<Base, theme_tag>;

        bool dark_;
        apply(auto&& base, app_theme d)
            : base_t(std::forward<decltype(base)>(base)), dark_(d.dark) {}

        bool is_dark_theme() const noexcept { return dark_; }
    };
};
```

### 3.2 在下层检测上层能力

```cpp
struct themed_widget {
    template<typename Base>
    struct apply : Base {
        using Base::Base;

        // 1) 硬依赖：缺少上层能力时编译期直接报错
        static_assert(win32pp::has_level<Base, win32pp::d2d_surface_tag>,
                      "themed_widget requires d2d_surface in an upper layer");

        // 2) 软依赖：有则联动，无则走默认行为
        bool should_use_dark() const noexcept {
            if constexpr (win32pp::has_level<Base, theme_tag>) {
                return this->template get_level<theme_tag>().is_dark_theme();
            } else {
                return false;
            }
        }
    };
};
```

### 3.3 多层同名 Tag 精确访问

如果同一链中多次打开了相同 Tag（例如多个 `open_level<panel_tag>`），可以：
- 用 `win32pp::level_count_v<MyLayered, panel_tag>` 获取总数；
- 用 `obj.get_level<panel_tag, 0>()`、`obj.get_level<panel_tag, 1>()` 分别精确访问每一层。

---

## 4. 特化 `apply_one<T>` 适配任意外部类型

对于无法修改源码的第三方类型或基础类型，可以在 `namespace win32pp` 中全特化或偏特化 `apply_one`：

```cpp
struct third_party_config {
    int refresh_hz;
};

template<>
struct win32pp::apply_one<third_party_config> {
    template<typename Base>
    struct apply : Base {
        int hz;
        apply(auto&& base, third_party_config cfg)
            : Base(std::forward<decltype(base)>(base)), hz(cfg.refresh_hz) {}
    };
};
```

之后即可直接将 `third_party_config{ 144 }` 放入 `win32pp::layered{ ... }`。

---

## 5. 需要运行时多态（Type Erasure）时的两种方案

`layered` 默认零虚函数，但支持两种正交的多态方式：

1. **侵入式虚基类 Head**：定义一个带虚函数的基类（如 `struct i_window { virtual ~i_window() = default; ... };`），通过 `layered{ redirect_to<i_window>{}, ... }` 或 `layered<i_window, ...>` 作为链根，即可直接用 `i_window*` / `std::unique_ptr<i_window>` 统一存放不同组合的窗口。
2. **非侵入式外部打表**：保持 `layered` 无虚函数，在外部用轻量 vtable / `std::function` 包装所需接口。

---

## 6. 编码与生命周期约定

### 6.1 窗口两阶段生命周期：`init()` / `destroy()` 链

`win32pp::window<Ds...>` 将 **C++ 内存生命周期（构造/析构）** 与 **OS 窗口资源生命周期（`init()` / `destroy()`）** 明确分离：

1. **构造阶段**：只初始化各层 C++ 成员内存，不创建 `HWND`。
2. **`create()` / `init()` 阶段**：先调用 `CreateWindowExW` 创建 `HWND`（同步派发 `WM_NCCREATE` / `WM_CREATE`），成功后自动沿继承链调用每层可选的 `init()`。
3. **`destroy()` 与 `~window()` 阶段**：
   - `window::destroy()` 沿继承链调用每层可选的 `destroy()`，最终由 `window_base::destroy()` 调用 `::DestroyWindow`（同步派发 `WM_DESTROY` / `WM_NCDESTROY`）。
   - `~window()` 会在**所有子层析构函数执行前**自动兜底调用一次 `destroy()`（幂等），确保 `destroy()` 链与 `WM_DESTROY` / `WM_NCDESTROY` 永远在所有派生层仍然存活时执行，避免析构期回调已析构对象的 UB。
   - **子层编写规范**：若自定义层重写了 `init()` 或 `destroy()`，必须显式调用 `Base::init()` / `Base::destroy()`（若存在同名重载导致遮蔽，需使用 `using Base::init;` / `using Base::destroy;`）。**在调用 `Base::destroy()` 之前，`this->hwnd()` 依然有效**，可安全释放依赖 `HWND` 的系统资源：

```cpp
struct my_hwnd_resource {
    template<typename Base>
    struct apply : Base {
        using Base::Base;

        void init() {
            Base::init(); // 由本层决定在 Base::init() 之前还是之后执行
            // 此时 this->hwnd() 有效
        }

        void destroy() noexcept {
            if (this->hwnd()) {
                // 在 Base::destroy() 之前，this->hwnd() 依然有效，安全清理依赖 HWND 的资源
            }
            Base::destroy();
        }
    };
};
```

### 6.2 声明式 `msg_handler` 与编译期 O(1) 完美哈希表（`static_dispatch_table`）

- 自定义 descriptor 无需维护 `handled_msgs` 数组或手写 `if (m.msg == ...)` 分支，只需在 `apply<Base>` 中声明 `static constexpr auto msg_handler = std::tuple{ ... };`：
  - **单消息多回调**：`std::tuple{ WM_SIZE, &free_fn, &apply::on_size }`（按顺序串联，返回 `std::nullopt` 自动往后落）；
  - **多消息嵌套**：`std::tuple{ std::tuple{ WM_CREATE, [](auto& self, const message& m, auto&& next){ ... } }, std::tuple{ WM_SIZE, &apply::on_size } }`；
  - 回调支持普通函数指针、非模板成员函数指针 `&apply::fn` 以及无捕获 lambda（需要洋葱模型 `auto&& next` 时使用泛型无捕获 lambda）。
- `static_dispatch_table<chain_t>` 在编译期（`consteval`）收集整条链的 `msg_handler`，自动计算零冲突乘法哈希参数并生成存放在 `.rdata` 中的静态哈希表；运行期 `dispatch_message()` 执行 **O(1) 无循环查表**（`(msg * kMult) >> kShift`），**零实例内存开销**，可通过 `WindowType::is_perfect_hash()` 和 `WindowType::dispatch_table()` 自省。

### 6.3 通用编码与全库 RAII 边界约定

- **Win32 全局符号统一 `::` 前缀**：所有原生 Win32 / COM / DirectX 函数与类型（如 `::HWND`、`::RECT`、`::ID2D1DeviceContext`、`::CreateWindowExW`）统一加 `::` 前缀，与 `win32pp` 自身类型清晰区分。
- **消息转发顺序**：
  - 初始化类消息（`WM_CREATE`、`WM_DPICHANGED`）：若本层依赖上层状态，先 `auto res = next(m);`（或 `Base::on_message(m)`）再执行本层逻辑；
  - 清理类消息（`WM_DESTROY`、`WM_NCDESTROY`）：先释放本层资源，再转发 `next(m)`；
  - 状态同步类消息（`WM_SIZE`、`WM_MOVE`、`WM_SETTEXT`）：更新状态后始终继续转发，不要吞噬消息。
- **COM 资源管理**：统一使用 `win32pp::com_ptr<T>`，并在 `WM_DESTROY` / `destroy()` 时主动释放与 `HWND` 绑定的设备/SwapChain/DirectComposition 资源。
- **非 RAII / 半 RAII 边界提示**：
  - `create_params` 中的 `cursor` / `background` / `menu` 为非拥有原生句柄，若传入自定义创建的 GDI 对象，释放责任归调用方；
  - `private_heap::alloc()` 返回裸 `void*`，单次分配需手动 `free()`（或等待整个 `private_heap` 析构时统一销毁）；
  - `duplicable::duplicate_raw()` 返回裸 `::HANDLE`，调用方需自行交由 `unique_handle` 等 RAII 类型托管；
  - `mutex_handle` 为内核互斥体句柄，获取后需成对调用 `release()`（用户态锁 `srw_lock` / `critical_section` 推荐直接配合 `std::unique_lock` / `std::shared_lock`）；
  - `make_tp_work` / `make_tp_timer` / `make_tp_wait` 传入的 `void* ctx` 以及 `submit_threadpool_work` 捕获的外部引用，需由调用方保证其生命周期覆盖回调执行完毕。

---

## 7. 新增文件归属速查

新增头文件时请遵循 `docs/architecture.md` 的单向分层约束：

- **纯 C++20 跨平台基础设施（零 Windows 头文件）** → `include/win32pp/core/
- **Windows OS 基础原语（COM、HANDLE、IO、时钟、注册表、编码等，不依赖 HWND）** → `include/win32pp/sys/``
- **Win32 窗口外壳 / 属性 / 系统集成（DPI、DWM、边框、定时器、托盘、剪贴板等）** → `include/win32pp/window/`
- **鼠标 / 键盘 / 快捷键 / IME / 触控等输入处理** → `include/win32pp/input/`
- **图形渲染后端（Direct2D、Vulkan 等）** → `include/win32pp/graphics/<backend>/` + 对应入口头文件 `graphics/<backend>.hpp`
- **窗口布局、视图树与前后端绑定** → `include/win32pp/ui/`

# win32pp

一个零第三方依赖、基于 C++20 参数化继承（Mixin Chain）与编译期层级感知（`level`）的现代 Windows 原生窗口与多后端图形包装库。

## 核心特点

- **声明式静态组合（`layered`）**：将窗口能力、外观、输入与渲染拆分为正交的 `descriptor`，编译期线性拼接，零虚函数开销。
- **编译期层级感知（`level`）**：下层 `descriptor` 可在编译期检测上层是否存在某项能力（`has_level<Base, Tag>`）、查询同名层嵌套深度（`level_of<Tag>()`）并穿透同名遮蔽精准访问指定层（`get_level<Tag, N>()`）。
- **过程型封装**：`window_config`、`dpi_aware`、`pointer_tracker` 等不仅负责创建参数，还自动监听对应 Win32 事件实时同步状态。
- **严格分层与可扩展后端**：`core` → `sys` → `window` → `input` / `graphics` → `ui` 单向依赖；`graphics/` 按后端拆分子目录（内置 Direct2D 1.1 快速预览/2D 后端，预留 Vulkan 等扩展位），CMake 目标按需链接。
- **零外部依赖**：纯 Header-Only，仅链接 Windows SDK 系统库，自带轻量 `win32pp::com_ptr<T>`。

## 目录结构

```text
win32pp/
├── CMakeLists.txt
├── README.md
├── docs/
│   ├── architecture.md          # 分层架构约束与核心实现原理
│   └── extending.md             # 自定义 Descriptor 与扩展开发指南
├── include/win32pp/
│   ├── win32pp.hpp              # 轻量总入口（core + sys + window + input）
│   ├── core/                    # [L1] 纯 C++20 语法核与基础工具
│   │   ├── invalid.hpp          # invalid_t / invalid_traits<T> 通用无效哨兵协议
│   │   ├── layered.hpp          # layered / apply_each / apply_one / redirect_to
│   │   ├── level.hpp            # invalid_t / open_level_base / has_level / get_level
│   ├── sys/                     # [L2] Windows OS 基础层（零 HWND 依赖）
│   │   ├── com_ptr.hpp          # 轻量 COM 智能指针
│   │   ├── ref.hpp              # 侵入式引用计数（ref_counted / ref_ptr / use_ref）
│   │   ├── handle.hpp           # handle_object（基于 layered）+ 无效值策略 + Closer + waitable / duplicable / io_*
│   │   └── clock.hpp            # QPC 高精度时钟（qpc_clock）
│   ├── window/                  # [L3] Win32 窗口宿主与可选特性
│   │   ├── dispatcher.hpp       # 去中心化编译期消息分发器（message / msg_result / 精确路由）
│   │   ├── window.hpp           # window_base、create()、消息/渲染循环与 window<Ds...> 宿主类
│   │   ├── config.hpp           # 聚合窗口配置 window_config（默认 quit_on_destroy = true）
│   │   ├── events.hpp           # 消息处理：on<Msg> / message_filter / quit_on_destroy
│   │   └── features/            # 可插拔 Win32 窗口特性
│   │       ├── dpi.hpp          # Per-Monitor V2 DPI 感知（dpi_aware）
│   │       ├── dwm.hpp          # Win11 Mica / Acrylic 材质与暗黑模式（dwm_backdrop）
│   │       └── borderless.hpp   # 无边框自定义标题栏与原生缩放/贴靠（borderless_frame）
│   ├── input/                   # [L4] 输入子系统（鼠标 / 键盘 / 后续 IME 等）
│   │   └── pointer.hpp          # DIP 感知指针追踪（pointer_tracker）
│   ├── graphics/                # [L4] 渲染后端（按需引入，与 input 同级解耦）
│   │   ├── d2d.hpp              # Direct2D 1.1 后端入口头文件
│   │   └── d2d/
│   │       └── surface.hpp      # Direct2D 1.1 + D3D11 + DXGI 1.3 + DirectComposition + on_render
│   └── ui/                      # [L5 规划中] 声明式窗口布局与前后端联通层
├── tests/
│   ├── test_sys.cpp             # sys 层（clock / handle / IO / ref_ptr）单元测试
│   ├── test_layered.cpp         # 语法核与 level 单元测试
│   └── test_window.cpp          # Win32 窗口与 Direct2D 1.1 集成测试
└── examples/
    ├── hello_window.cpp         # Win11 Mica + Direct2D 1.1 基础示例
    └── modern_dashboard.cpp     # 无边框 Mica + 极光光晕 + 高刷波形 Dashboard 示例
```

## 快速构建与测试

需要支持 C++20 的 MSVC（Visual Studio 2022/2026）与 CMake >= 3.20：

```bat
call D:\Visual_Studio\VC\Auxiliary\Build\vcvars64.bat
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

CMake 目标说明：
- `win32pp::win32pp`：基础目标（`core` + `window` + `input`，仅链接 `user32` / `gdi32` / `dwmapi`）。
- `win32pp::d2d`：Direct2D 1.1 后端目标（包含 `win32pp::win32pp`，额外链接 `d2d1` / `d3d11` / `dxgi` / `dwrite` / `dcomp`）。

构建完成后可直接运行示例程序：
- `build\hello_window.exe`
- `build\modern_dashboard.exe`

## 快速上手

### 1. 最小 Win32 窗口（仅依赖 `win32pp::win32pp`）

```cpp
#include "win32pp/win32pp.hpp"

int WINAPI wWinMain(::HINSTANCE, ::HINSTANCE, ::PWSTR, int cmd_show) {
    using namespace win32pp;

    auto wnd = layered{
        redirect_to<window_base>{},
        window_title{ L"Hello win32pp" },
        window_size{ 640, 400 },
        on<WM_LBUTTONDOWN>([](auto& self, const message&) {
            self.set_title(L"Clicked!");
        }),
        quit_on_destroy{}
    };

    if (!win32pp::create(wnd)) return 1;
    wnd.show(cmd_show);
    wnd.update();
    return run_message_loop();
}
```

### 2. Win11 Mica + 高 DPI + Direct2D 1.1 窗口（链接 `win32pp::d2d`）

```cpp
#include "win32pp/win32pp.hpp"
#include "win32pp/graphics/d2d.hpp"

int WINAPI wWinMain(::HINSTANCE, ::HINSTANCE, ::PWSTR, int cmd_show) {
    using namespace win32pp;

    auto wnd = layered{
        redirect_to<window_base>{},
        dpi_aware{},
        dwm_backdrop{ backdrop_kind::mica, theme_mode::follow_system },
        window_title{ L"win32pp Modern" },
        window_size{ 800, 500 },
        d2d_surface{},
        on_render{ [](auto& self, ::ID2D1DeviceContext& ctx) {
            ctx.Clear(::D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f)); // 透出 Mica 材质
            // 使用 ctx 与 self.dwrite_factory() 进行硬件加速绘制
        } },
        quit_on_destroy{}
    };

    if (!win32pp::create(wnd)) return 1;
    wnd.show(cmd_show);
    wnd.update();
    return run_message_loop();
}
```

> 若需要吃满 120Hz / 144Hz / 240Hz 高刷新率屏幕，请使用 `run_render_loop([&] { app.draw_now(1); })`，由 DXGI Waitable SwapChain 自动同步显示器原生刷新率。

## 文档导航

- 架构设计与分层规范：[docs/architecture.md](docs/architecture.md)
- 自定义 Descriptor 与扩展开发指南：[docs/extending.md](docs/extending.md)

#pragma once

// L1: core (pure C++20, platform-independent)
#include "win32pp/core/invalid.hpp"
#include "win32pp/core/layered.hpp"
#include "win32pp/core/level.hpp"

#ifdef _WIN32
// L2: sys core (Windows OS primitives, zero HWND dependency)
// Specialized sys modules (sync, file, mapping, pipe, registry, module, process, heap, thread_pool, iocp)
// are included on demand via "win32pp/sys/<module>.hpp".
#include "win32pp/sys/clock.hpp"
#include "win32pp/sys/com_ptr.hpp"
#include "win32pp/sys/encoding.hpp"
#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"
#include "win32pp/sys/ref.hpp"

// L3: window
#include "win32pp/window/dispatcher.hpp"
#include "win32pp/window/window.hpp"
#include "win32pp/window/config.hpp"
#include "win32pp/window/events.hpp"
#include "win32pp/window/features/dpi.hpp"
#include "win32pp/window/features/dwm.hpp"
#include "win32pp/window/features/borderless.hpp"

// L4: input
#include "win32pp/input/pointer.hpp"
#endif

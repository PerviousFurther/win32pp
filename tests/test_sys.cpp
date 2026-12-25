#include "win32pp/core/invalid.hpp"
#include "win32pp/core/layered.hpp"
#include "win32pp/core/level.hpp"
#include "win32pp/sys/clock.hpp"
#include "win32pp/sys/com_ptr.hpp"
#include "win32pp/sys/encoding.hpp"
#include "win32pp/sys/error.hpp"
#include "win32pp/sys/file.hpp"
#include "win32pp/sys/handle.hpp"
#include "win32pp/sys/heap.hpp"
#include "win32pp/sys/iocp.hpp"
#include "win32pp/sys/mapping.hpp"
#include "win32pp/sys/module.hpp"
#include "win32pp/sys/pipe.hpp"
#include "win32pp/sys/process.hpp"
#include "win32pp/sys/ref.hpp"
#include "win32pp/sys/registry.hpp"
#include "win32pp/sys/sync.hpp"
#include "win32pp/sys/thread_pool.hpp"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#define REQUIRE(expr)                                                               \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #expr "\n"; \
            std::exit(1);                                                           \
        }                                                                           \
    } while (false)

struct shared_event_tag {};

struct destroy_tracker {
    bool* destroyed = nullptr;

    template<typename Base>
    struct apply : Base {
        bool* destroyed_ = nullptr;

        apply(auto&& base, destroy_tracker d)
            : Base(std::forward<decltype(base)>(base)), destroyed_(d.destroyed) {}

        ~apply() {
            if (destroyed_) {
                *destroyed_ = true;
            }
        }
    };
};

int main() {
    using namespace win32pp;

    // 0. Compile-time EBO & strong-type isolation checks across P0-P2 handles
    static_assert(sizeof(unique_handle)               == sizeof(::HANDLE));
    static_assert(sizeof(unique_event)                == sizeof(::HANDLE));
    static_assert(sizeof(unique_file_handle)          == sizeof(::HANDLE));
    static_assert(sizeof(unique_find_handle)          == sizeof(::HANDLE));
    static_assert(sizeof(unique_hkey)                 == sizeof(::HKEY));
    static_assert(sizeof(unique_module)               == sizeof(::HMODULE));
    static_assert(sizeof(unique_view)                 == sizeof(void*));
    static_assert(sizeof(unique_local_mem)            == sizeof(::HLOCAL));
    static_assert(sizeof(unique_global_mem)           == sizeof(::HGLOBAL));
    static_assert(sizeof(unique_co_task_mem<wchar_t>) == sizeof(wchar_t*));
    static_assert(sizeof(unique_heap)                 == sizeof(::HANDLE));
    static_assert(sizeof(unique_virtual_mem)          == sizeof(void*));
    static_assert(sizeof(event_handle)                == sizeof(::HANDLE));
    static_assert(sizeof(mutex_handle)                == sizeof(::HANDLE));
    static_assert(sizeof(semaphore_handle)            == sizeof(::HANDLE));
    static_assert(sizeof(waitable_timer_handle)       == sizeof(::HANDLE));
    static_assert(sizeof(reg_key)                     == sizeof(::HKEY));
    static_assert(sizeof(dynamic_library)             == sizeof(::HMODULE));
    static_assert(sizeof(process_handle)              == sizeof(::HANDLE));
    static_assert(sizeof(thread_handle)               == sizeof(::HANDLE));
    static_assert(sizeof(private_heap)                == sizeof(::HANDLE));
    static_assert(sizeof(tp_work)                     == sizeof(::PTP_WORK));
    static_assert(sizeof(tp_timer)                    == sizeof(::PTP_TIMER));
    static_assert(sizeof(tp_wait)                     == sizeof(::PTP_WAIT));
    static_assert(sizeof(iocp_handle)                 == sizeof(::HANDLE));

    static_assert(!std::is_same_v<unique_handle, unique_find_handle>);
    static_assert(kernel_handle<unique_handle>);
    static_assert(!kernel_handle<unique_find_handle>);
    static_assert(!kernel_handle<unique_hkey>);
    static_assert(waitable_handle<event_handle>);
    static_assert(waitable_handle<process_handle>);

    // 1. qpc_clock basic sanity
    {
        qpc_clock clk;
        REQUIRE(qpc_clock::frequency() > 0);
        REQUIRE(qpc_clock::now_ticks() > 0);
        float dt = clk.tick();
        REQUIRE(dt >= 0.0f);
        REQUIRE(clk.elapsed_seconds() >= 0.0f);
    }

    // 2. P0: handle sentinels + Win32 allocator handles (Local/Global/CoTaskMem)
    {
        unique_handle empty_h = invalid;
        REQUIRE(!empty_h.is_valid());
        REQUIRE(empty_h == invalid);

        unique_handle invalid_h(INVALID_HANDLE_VALUE);
        REQUIRE(!invalid_h.is_valid());
        REQUIRE(invalid_h == invalid);

        unique_file_handle f_empty;
        REQUIRE(f_empty.get() == INVALID_HANDLE_VALUE);
        REQUIRE(f_empty == invalid);

        unique_local_mem lm(::LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, 64));
        REQUIRE(lm.is_valid());
        unique_local_mem lm2(std::move(lm));
        REQUIRE(lm == invalid);
        REQUIRE(lm2.is_valid());

        unique_global_mem gm(::GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, 64));
        REQUIRE(gm.is_valid());

        unique_co_task_mem<wchar_t> cm(static_cast<wchar_t*>(::CoTaskMemAlloc(32 * sizeof(wchar_t))));
        REQUIRE(cm.is_valid());
        cm.reset();
        REQUIRE(cm == invalid);
    }

    // 3. P0: error & result<T> & result<void>
    {
        const win32_error e{ ERROR_FILE_NOT_FOUND };
        REQUIRE(!e.ok());
        REQUIRE(static_cast<bool>(e));
        REQUIRE(!e.message().empty());
        REQUIRE(FAILED(e.to_hresult()));

        const hresult_error hr{ E_INVALIDARG };
        REQUIRE(hr.failed());
        REQUIRE(!hr.ok());

        result<int> ok_r = 42;
        REQUIRE(ok_r.has_value());
        REQUIRE(*ok_r == 42);
        REQUIRE(ok_r.value_or(0) == 42);

        result<int> err_r = fail_win32(ERROR_ACCESS_DENIED);
        REQUIRE(!err_r.has_value());
        REQUIRE(err_r.error().code == ERROR_ACCESS_DENIED);
        REQUIRE(err_r.value_or(99) == 99);

        result<void> ok_v{};
        REQUIRE(ok_v.has_value());
        result<void> err_v = fail_win32(ERROR_INVALID_PARAMETER);
        REQUIRE(!err_v.has_value());
        REQUIRE(err_v.error().code == ERROR_INVALID_PARAMETER);
    }

    // 4. P0: encoding (UTF-8 <-> UTF-16)
    {
        REQUIRE(to_wide("").empty());
        REQUIRE(to_utf8(L"").empty());

        const std::string utf8 = "Hello win32pp \xE4\xB8\xAD\xE6\x96\x87 \xF0\x9F\x9A\x80";
        const std::wstring wide = to_wide(utf8);
        REQUIRE(!wide.empty());
        REQUIRE(to_utf8(wide) == utf8);

        // Long string (> stack fast-path)
        std::string long_s(1024, 'A');
        long_s += "\xE6\xB5\x8B\xE8\xAF\x95";
        REQUIRE(to_utf8(to_wide(long_s)) == long_s);
    }

    // 5. P0: com_apartment RAII
    {
        com_apartment com(com_init_mode::mta);
        REQUIRE(com.ok() || com.hr() == RPC_E_CHANGED_MODE);
        com_apartment com2(std::move(com));
        REQUIRE(com2.ok() || com2.hr() == RPC_E_CHANGED_MODE);
    }

    // 6. P0: ref_counted + use_ref + duplicable
    {
        using dup_event_t = handle_object<::HANDLE, invalid_null, close_kernel_handle, waitable, duplicable>;
        static_assert(sizeof(dup_event_t) == sizeof(::HANDLE));

        dup_event_t ev1(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
        REQUIRE(ev1.is_valid());
        unique_event ev2(ev1.duplicate_raw());
        REQUIRE(ev2.is_valid());
        REQUIRE(::SetEvent(ev1.native_handle()) != FALSE);
        ev1.close();
        REQUIRE(ev2.is_signaled());

        bool destroyed = false;
        using event_t = layered<handle_base, waitable, destroy_tracker, ref_counted>;
        auto ev = make_ref<event_t>(waitable{}, destroy_tracker{ &destroyed }, ref_counted{});
        static_assert(has_level<event_t, ref_counted_tag>);
        ev->attach(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
        {
            auto consumer = layered{ use_ref<shared_event_tag>(ev) };
            REQUIRE(ev->use_count() == 2);
            auto& bound = consumer.get_level<shared_event_tag>().resource();
            REQUIRE(::SetEvent(bound.native_handle()) != FALSE);
            REQUIRE(bound.is_signaled());
        }
        REQUIRE(!destroyed);
        ev.reset();
        REQUIRE(destroyed);
    }

    // 7. P1: sync (event / mutex / semaphore / waitable_timer / wait_any / wait_all / srw_lock / cs / cv)
    {
        auto ev_a = make_event(true, false);
        auto ev_b = make_event(true, false);
        REQUIRE(ev_a && ev_b);
        REQUIRE(wait_any(0, *ev_a, *ev_b) == WAIT_TIMEOUT);
        REQUIRE(ev_b->set());
        REQUIRE(wait_any(100, *ev_a, *ev_b) == WAIT_OBJECT_0 + 1);
        REQUIRE(ev_a->set());
        REQUIRE(wait_all(100, *ev_a, *ev_b) == WAIT_OBJECT_0);
        REQUIRE(ev_a->reset_event());
        REQUIRE(!ev_a->is_signaled());

        auto mtx = make_mutex(true);
        REQUIRE(mtx);
        REQUIRE(mtx->release_mutex());

        auto sem = make_semaphore(0, 2);
        REQUIRE(sem);
        REQUIRE(sem->wait(0) == WAIT_TIMEOUT);
        REQUIRE(sem->release(2));
        REQUIRE(sem->wait(0) == WAIT_OBJECT_0);
        REQUIRE(sem->wait(0) == WAIT_OBJECT_0);
        REQUIRE(sem->wait(0) == WAIT_TIMEOUT);

        auto tmr = make_waitable_timer(true, true);
        REQUIRE(tmr);
        REQUIRE(tmr->set_relative_ms(5));
        REQUIRE(tmr->wait(500) == WAIT_OBJECT_0);

        srw_lock srw;
        {
            std::unique_lock lk(srw);
            REQUIRE(!srw.try_lock());
        }
        {
            std::shared_lock slk(srw);
            REQUIRE(srw.try_lock_shared());
            srw.unlock_shared();
        }

        critical_section cs;
        {
            std::unique_lock lk(cs);
            REQUIRE(cs.try_lock());
            cs.unlock();
        }

        condition_var cv;
        bool ready = false;
        std::thread notifier([&] {
            std::unique_lock lk(srw);
            ready = true;
            cv.notify_one();
        });
        {
            std::unique_lock lk(srw);
            while (!ready) {
                REQUIRE(cv.wait(srw, 2000));
            }
        }
        notifier.join();
    }

    // 8. P1: file + file_finder
    {
        wchar_t temp_dir[MAX_PATH]{};
        const ::DWORD n = ::GetTempPathW(MAX_PATH, temp_dir);
        REQUIRE(n > 0);
        const std::wstring test_path = std::wstring(temp_dir) + L"win32pp_sys_test_" +
                                       std::to_wstring(::GetCurrentProcessId()) + L".bin";

        const std::string payload = "win32pp-file-payload-12345";
        const std::span<const std::byte> bytes(
            reinterpret_cast<const std::byte*>(payload.data()), payload.size());

        auto wr = write_all_bytes(test_path, bytes);
        REQUIRE(wr);

        auto rd = read_all_bytes(test_path);
        REQUIRE(rd);
        REQUIRE(rd->size() == payload.size());
        REQUIRE(std::memcmp(rd->data(), payload.data(), payload.size()) == 0);

        auto finder = file_finder::open(test_path);
        REQUIRE(finder && finder->has_entry());
        REQUIRE(!finder->is_directory());

        ::DeleteFileW(test_path.c_str());
    }

    // 9. P1: mapping (shared memory)
    {
        auto shm = create_shared_memory(4096);
        REQUIRE(shm);
        auto view = map_view(*shm, 4096, 0, FILE_MAP_ALL_ACCESS);
        REQUIRE(view && view->is_valid() && view->size() == 4096);
        const char msg[] = "win32pp-shm";
        std::memcpy(view->data(), msg, sizeof(msg));
        REQUIRE(std::strcmp(static_cast<const char*>(view->data()), msg) == 0);
    }

    // 10. P1: pipe (anonymous pipe + std::span)
    {
        auto pipe = make_anonymous_pipe();
        REQUIRE(pipe);

        const char msg[] = "win32pp-pipe-span";
        const std::span<const std::byte> src(
            reinterpret_cast<const std::byte*>(msg), sizeof(msg) - 1);
        ::DWORD written = 0;
        REQUIRE(pipe->writer.write(src, &written));
        REQUIRE(written == sizeof(msg) - 1);

        std::byte buf[32]{};
        ::DWORD read_n = 0;
        REQUIRE(pipe->reader.read(std::span<std::byte>(buf), &read_n));
        REQUIRE(read_n == sizeof(msg) - 1);
        REQUIRE(std::string(reinterpret_cast<const char*>(buf), read_n) == "win32pp-pipe-span");
    }

    // 11. P1: registry (HKCU temp key + notify_change + cleanup)
    {
        const std::wstring subkey = L"Software\\win32pp_test_" + std::to_wstring(::GetCurrentProcessId());
        {
            auto key = create_reg_key(HKEY_CURRENT_USER, subkey);
            REQUIRE(key);

            REQUIRE(key->write_dword(L"dw", 0x12345678u));
            auto dw = key->read_dword(L"dw");
            REQUIRE(dw && *dw == 0x12345678u);

            REQUIRE(key->write_qword(L"qw", 0x1122334455667788ULL));
            auto qw = key->read_qword(L"qw");
            REQUIRE(qw && *qw == 0x1122334455667788ULL);

            REQUIRE(key->write_string(L"str", L"win32pp-reg"));
            auto s = key->read_string(L"str");
            REQUIRE(s && *s == L"win32pp-reg");

            const std::byte raw_bin[] = { std::byte{ 0xAA }, std::byte{ 0xBB }, std::byte{ 0xCC } };
            REQUIRE(key->write_binary(L"bin", raw_bin));
            auto bin = key->read_binary(L"bin");
            REQUIRE(bin && bin->size() == 3 && (*bin)[1] == std::byte{ 0xBB });

            auto ev = make_event(true, false);
            REQUIRE(ev);
            REQUIRE(key->notify_change(*ev, false, REG_NOTIFY_CHANGE_LAST_SET, true));
            REQUIRE(key->write_dword(L"dw", 42u));
            REQUIRE(ev->wait(1000) == WAIT_OBJECT_0);
        }
        REQUIRE(delete_reg_tree(HKEY_CURRENT_USER, subkey));
    }

    // 12. P2: module (dynamic_library)
    {
        auto mod = load_library(L"kernel32.dll");
        REQUIRE(mod);
        using get_pid_fn = ::DWORD (WINAPI*)();
        auto* fn = mod->get_proc<get_pid_fn>("GetCurrentProcessId");
        REQUIRE(fn != nullptr);
        REQUIRE(fn() == ::GetCurrentProcessId());
        auto p = mod->path();
        REQUIRE(p && !p->empty());
    }

    // 13. P2: process (spawn_process + stdout pipe capture)
    {
        auto pipe = make_anonymous_pipe(0, true);
        REQUIRE(pipe);
        // Prevent child from inheriting the read end so EOF arrives when child exits
        REQUIRE(::SetHandleInformation(pipe->reader.native_handle(), HANDLE_FLAG_INHERIT, 0) != FALSE);

        spawn_options opts{};
        opts.creation_flags = CREATE_NO_WINDOW;
        opts.std_output     = pipe->writer.native_handle();
        opts.std_error      = pipe->writer.native_handle();

        auto child = spawn_process(L"cmd.exe /c echo win32pp-proc-ok", opts);
        REQUIRE(child);
        pipe->writer.close(); // Close parent's copy of write end

        std::string captured;
        char chunk[128];
        ::DWORD got = 0;
        while (pipe->reader.read(chunk, sizeof(chunk), &got) && got > 0) {
            captured.append(chunk, got);
        }
        REQUIRE(child->process.wait(5000) == WAIT_OBJECT_0);
        auto code = child->process.exit_code();
        REQUIRE(code && *code == 0);
        REQUIRE(captured.find("win32pp-proc-ok") != std::string::npos);
    }

    // 14. P2: heap (private_heap + virtual_region)
    {
        auto heap = make_private_heap();
        REQUIRE(heap);
        (void)heap->enable_lfh();
        void* p = heap->alloc(128, HEAP_ZERO_MEMORY);
        REQUIRE(p != nullptr);
        REQUIRE(heap->size_of(p) >= 128);
        p = heap->realloc(p, 256, HEAP_ZERO_MEMORY);
        REQUIRE(p != nullptr);
        REQUIRE(heap->free(p));

        auto vr = virtual_region::reserve_and_commit(4096);
        REQUIRE(vr && vr->is_valid() && vr->size() == 4096);
        vr->as_bytes()[0] = std::byte{ 0x5A };
        REQUIRE(vr->as_const_bytes()[0] == std::byte{ 0x5A });
        auto old_prot = vr->protect(PAGE_READONLY);
        REQUIRE(old_prot);
    }

    // 15. P2: thread_pool (submit_threadpool_work + tp_work + tp_timer)
    {
        auto done = make_event(true, false);
        REQUIRE(done);
        std::atomic<int> counter{ 0 };
        REQUIRE(submit_threadpool_work([&] {
            counter.fetch_add(1, std::memory_order_relaxed);
            (void)done->set();
        }));
        REQUIRE(done->wait(5000) == WAIT_OBJECT_0);
        REQUIRE(counter.load() == 1);

        auto work = make_tp_work([](::PTP_CALLBACK_INSTANCE, ::PVOID ctx, ::PTP_WORK) {
            static_cast<std::atomic<int>*>(ctx)->fetch_add(1, std::memory_order_relaxed);
        }, &counter);
        REQUIRE(work);
        work->submit();
        work->wait();
        REQUIRE(counter.load() == 2);

        auto tmr_done = make_event(true, false);
        REQUIRE(tmr_done);
        auto tmr = make_tp_timer([](::PTP_CALLBACK_INSTANCE, ::PVOID ctx, ::PTP_TIMER) {
            (void)static_cast<event_handle*>(ctx)->set();
        }, &(*tmr_done));
        REQUIRE(tmr);
        tmr->set_relative_ms(5);
        REQUIRE(tmr_done->wait(2000) == WAIT_OBJECT_0);
        tmr->stop();
        tmr->wait();
    }

    // 16. P2: iocp
    {
        auto iocp = make_iocp(1);
        REQUIRE(iocp);
        REQUIRE(iocp->post(123, 0xCAFEu, nullptr));
        auto pkt = iocp->dequeue(1000);
        REQUIRE(pkt);
        REQUIRE(pkt->bytes_transferred == 123);
        REQUIRE(pkt->completion_key == 0xCAFEu);
        REQUIRE(pkt->overlapped == nullptr);
    }

    std::cout << "[test_sys] All P0-P2 checks passed!\n";
    return 0;
}

cmake_minimum_required(VERSION 3.20)
project(win32pp VERSION 0.1.0 LANGUAGES CXX)

# Base target: core + sys + window + input (no heavy graphics backend dependencies)
add_library(win32pp INTERFACE)
add_library(win32pp::win32pp ALIAS win32pp)

target_include_directories(win32pp INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_compile_features(win32pp INTERFACE cxx_std_20)

if(WIN32)
    target_compile_definitions(win32pp INTERFACE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(win32pp INTERFACE user32 gdi32 dwmapi ole32 advapi32)
endif()

# Direct2D 1.1 + DirectWrite + DirectComposition backend target
add_library(win32pp_d2d INTERFACE)
add_library(win32pp::d2d ALIAS win32pp_d2d)
target_link_libraries(win32pp_d2d INTERFACE win32pp::win32pp)

if(WIN32)
    target_link_libraries(win32pp_d2d INTERFACE d2d1 d3d11 dxgi dwrite dcomp)
endif()

option(WIN32PP_BUILD_TESTS "Build win32pp unit and integration tests" ON)
option(WIN32PP_BUILD_EXAMPLES "Build win32pp examples" ON)

function(win32pp_apply_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

if(WIN32PP_BUILD_TESTS)
    enable_testing()

    add_executable(test_layered tests/test_layered.cpp)
    target_link_libraries(test_layered PRIVATE win32pp::win32pp)
    win32pp_apply_warnings(test_layered)
    add_test(NAME test_layered COMMAND test_layered)

    if(WIN32)
        add_executable(test_sys tests/test_sys.cpp)
        target_link_libraries(test_sys PRIVATE win32pp::win32pp)
        win32pp_apply_warnings(test_sys)
        add_test(NAME test_sys COMMAND test_sys)

        add_executable(test_window tests/test_window.cpp)
        target_link_libraries(test_window PRIVATE win32pp::d2d)
        win32pp_apply_warnings(test_window)
        add_test(NAME test_window COMMAND test_window)
    endif()
endif()

if(WIN32PP_BUILD_EXAMPLES AND WIN32)
    add_executable(hello_window WIN32 examples/hello_window.cpp)
    target_link_libraries(hello_window PRIVATE win32pp::d2d)
    win32pp_apply_warnings(hello_window)

    add_executable(modern_dashboard WIN32 examples/modern_dashboard.cpp)
    target_link_libraries(modern_dashboard PRIVATE win32pp::d2d)
    win32pp_apply_warnings(modern_dashboard)
endif()

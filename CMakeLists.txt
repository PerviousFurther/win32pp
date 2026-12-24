cmake_minimum_required(VERSION 3.20)
project(win32pp VERSION 0.1.0 LANGUAGES CXX)

add_library(win32pp INTERFACE)
add_library(win32pp::win32pp ALIAS win32pp)

target_include_directories(win32pp INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_compile_features(win32pp INTERFACE cxx_std_20)

if(WIN32)
    target_compile_definitions(win32pp INTERFACE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(win32pp INTERFACE user32 gdi32)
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
        add_executable(test_window tests/test_window.cpp)
        target_link_libraries(test_window PRIVATE win32pp::win32pp)
        win32pp_apply_warnings(test_window)
        add_test(NAME test_window COMMAND test_window)
    endif()
endif()

if(WIN32PP_BUILD_EXAMPLES AND WIN32)
    add_executable(hello_window WIN32 examples/hello_window.cpp)
    target_link_libraries(hello_window PRIVATE win32pp::win32pp)
    win32pp_apply_warnings(hello_window)
endif()

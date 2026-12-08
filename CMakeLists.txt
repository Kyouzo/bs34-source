cmake_minimum_required(VERSION 3.20)
project(bs_cpp_ui LANGUAGES C CXX)

# The C++ side is the UI only: Present hook, ImGui, input capture.
# The core (loader, bridge, Python runtime, wire formats) is Rust under crates/.
# Boundary between them is the existing UDP 47200 state feed and root.txt.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui-master")
set(MINHOOK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/minhook-master")

add_library(bs_overlay SHARED
    src/overlay/overlay.cpp
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${MINHOOK_DIR}/src/buffer.c"
    "${MINHOOK_DIR}/src/hook.c"
    "${MINHOOK_DIR}/src/trampoline.c"
    "${MINHOOK_DIR}/src/hde/hde64.c"
)
target_include_directories(bs_overlay PRIVATE
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${MINHOOK_DIR}/include"
    "${MINHOOK_DIR}/src"
    "${MINHOOK_DIR}/src/hde"
    src
    src/overlay
)
target_compile_definitions(bs_overlay PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(bs_overlay PRIVATE d3d11 dxgi d3dcompiler dcomp dwmapi user32 ws2_32 d2d1 dwrite dxguid)

# The overlay is manual-mapped: the loader reserves no TLS slot for it, so any
# compiler-generated loader-TLS access reads a foreign index. `thread_local` is
# gone from our code, and magic statics are lowered to a plain guard byte here.
# Target-wide because ImGui/backends are compiled into the same image.
if(MSVC)
    target_compile_options(bs_overlay PRIVATE "/Zc:threadSafeInit-")
endif()

# Strict warnings for project code only: third-party ImGui/MinHook sources stay
# at their upstream defaults.
if(MSVC)
    set_source_files_properties(src/overlay/overlay.cpp PROPERTIES
        COMPILE_OPTIONS "/W4;/permissive-;/utf-8")
endif()

set_target_properties(bs_overlay PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
)

# HWID spoofer: manual-mapped before the bridge, hooks the identity APIs in
# system DLLs and keeps the trace files empty. No ImGui, no overlay code.
add_library(bs_spoofer SHARED
    src/spoofer/spoofer.cpp
    src/spoofer/profile.cpp
    src/spoofer/cleaner.cpp
    src/spoofer/hooks_identity.cpp
    src/spoofer/hooks_network.cpp
    src/spoofer/hooks_storage.cpp
    src/spoofer/hooks_com.cpp
    src/spoofer/hooks_tpm.cpp
    src/spoofer/hooks_memory.cpp
    "${MINHOOK_DIR}/src/buffer.c"
    "${MINHOOK_DIR}/src/hook.c"
    "${MINHOOK_DIR}/src/trampoline.c"
    "${MINHOOK_DIR}/src/hde/hde64.c"
)
target_include_directories(bs_spoofer PRIVATE
    "${MINHOOK_DIR}/include"
    "${MINHOOK_DIR}/src"
    "${MINHOOK_DIR}/src/hde"
    src/spoofer
)
target_compile_definitions(bs_spoofer PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS
    _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000000)
target_link_libraries(bs_spoofer PRIVATE
    advapi32 user32 iphlpapi dxgi dxguid ole32 oleaut32 wbemuuid bcrypt shell32
)

if(MSVC)
    set(SPOOFER_SOURCES
        src/spoofer/spoofer.cpp
        src/spoofer/profile.cpp
        src/spoofer/cleaner.cpp
        src/spoofer/hooks_identity.cpp
        src/spoofer/hooks_network.cpp
        src/spoofer/hooks_storage.cpp
        src/spoofer/hooks_com.cpp
        src/spoofer/hooks_tpm.cpp
        src/spoofer/hooks_memory.cpp
    )
    set_source_files_properties(${SPOOFER_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/W4;/permissive-;/utf-8")
endif()

set_target_properties(bs_spoofer PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
)

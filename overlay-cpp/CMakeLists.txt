cmake_minimum_required(VERSION 3.20)
project(MigotoStudioOverlay LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG v1.91.5
  GIT_SHALLOW TRUE
)
FetchContent_Declare(
  minhook
  GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
  GIT_TAG v1.3.3
  GIT_SHALLOW TRUE
)
FetchContent_Declare(
  nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG v3.11.3
  GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(imgui nlohmann_json)
FetchContent_GetProperties(minhook)
if(NOT minhook_POPULATED)
  FetchContent_Populate(minhook)
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(MINHOOK_HDE_SRC ${minhook_SOURCE_DIR}/src/hde/hde64.c)
  set(PROXY_DEF_FILE src/d3d11_proxy.def)
else()
  set(MINHOOK_HDE_SRC ${minhook_SOURCE_DIR}/src/hde/hde32.c)
  set(PROXY_DEF_FILE src/d3d11_proxy_x86.def)
endif()

add_library(MigotoStudioOverlay SHARED
  src/dllmain.cpp
  src/profile_store.cpp
  src/shader_tracker.cpp
  src/glass_blur.cpp
  src/dx12_blur.cpp
  src/dx12_backend.cpp
  src/overlay_ui.cpp
  ${PROXY_DEF_FILE}
  ${minhook_SOURCE_DIR}/src/buffer.c
  ${minhook_SOURCE_DIR}/src/hook.c
  ${minhook_SOURCE_DIR}/src/trampoline.c
  ${MINHOOK_HDE_SRC}
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp
)

target_include_directories(MigotoStudioOverlay PRIVATE
  src
  ${minhook_SOURCE_DIR}/include
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
)

target_compile_definitions(MigotoStudioOverlay PRIVATE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
  _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
  target_compile_options(MigotoStudioOverlay PRIVATE /utf-8)
endif()

target_link_libraries(MigotoStudioOverlay PRIVATE
  nlohmann_json::nlohmann_json
  d3d11
  d3d12
  dxgi
  d3dcompiler
  user32
  shell32
  ole32
)

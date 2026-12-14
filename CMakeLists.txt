cmake_minimum_required(VERSION 3.20)
project(FO76NeuralRender LANGUAGES CXX ASM_MASM)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Build with Visual Studio 2022, x64 (cmake -A x64).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")   # no VC++ redistributable needed

set(SL_SDK_DIR "" CACHE PATH "Root of the extracted NVIDIA Streamline SDK (optional)")

add_library(fo76nr SHARED
  src/proxy.cpp src/hooks.cpp src/diag.cpp src/util.cpp
  src/forwarders.asm src/exports.def)
set_target_properties(fo76nr PROPERTIES OUTPUT_NAME d3d11)
target_compile_definitions(fo76nr PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(fo76nr PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive->)
# Never link d3d11.lib: this DLL *is* d3d11.dll.
target_link_libraries(fo76nr PRIVATE user32)

if(SL_SDK_DIR)
  file(GLOB_RECURSE SL_HEADER "${SL_SDK_DIR}/sl.h")
  file(GLOB_RECURSE SL_LIB "${SL_SDK_DIR}/sl.interposer.lib")
  list(FILTER SL_LIB EXCLUDE REGEX "[Dd]ebug")
  if(NOT SL_HEADER OR NOT SL_LIB)
    message(FATAL_ERROR "sl.h or sl.interposer.lib not found under ${SL_SDK_DIR}")
  endif()
  list(GET SL_HEADER 0 SL_HEADER)
  list(GET SL_LIB 0 SL_LIB)
  get_filename_component(SL_INCLUDE "${SL_HEADER}" DIRECTORY)
  message(STATUS "Streamline: ${SL_INCLUDE} / ${SL_LIB}")
  target_sources(fo76nr PRIVATE src/sl_bridge.cpp)
  target_include_directories(fo76nr PRIVATE "${SL_INCLUDE}")
  # Delay-load so sl.interposer.dll can live in the FO76NeuralRender subfolder.
  target_link_libraries(fo76nr PRIVATE "${SL_LIB}" delayimp)
  target_link_options(fo76nr PRIVATE /DELAYLOAD:sl.interposer.dll)
else()
  message(STATUS "Streamline SDK not set: building diagnostics-only")
  target_sources(fo76nr PRIVATE src/sl_stub.cpp)
endif()

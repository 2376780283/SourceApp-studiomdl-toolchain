cmake_minimum_required(VERSION 3.22)
project(source_mathlib_spike LANGUAGES CXX)

# Research/build spike only. This compiles Source translation units in place;
# it does not copy or redistribute Source implementation files.
set(SOURCE_ENGINE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../source-engine" CACHE PATH "Source engine checkout")
if(NOT EXISTS "${SOURCE_ENGINE_ROOT}/mathlib/mathlib_base.cpp")
    message(FATAL_ERROR "SOURCE_ENGINE_ROOT must point at this checkout's source-engine directory")
endif()

add_library(source_mathlib_base OBJECT
    "${SOURCE_ENGINE_ROOT}/mathlib/mathlib_base.cpp"
    "${SOURCE_ENGINE_ROOT}/mathlib/sseconst.cpp"
    "${SOURCE_ENGINE_ROOT}/mathlib/color_conversion.cpp"
    platform_stubs.cpp
)
target_include_directories(source_mathlib_base PRIVATE
    "${SOURCE_ENGINE_ROOT}"
    "${SOURCE_ENGINE_ROOT}/common"
    "${SOURCE_ENGINE_ROOT}/public"
    "${SOURCE_ENGINE_ROOT}/public/tier0"
    "${SOURCE_ENGINE_ROOT}/public/mathlib"
)
target_compile_definitions(source_mathlib_base PRIVATE MATHLIB_LIB POSIX GNUC LINUX _LINUX PLATFORM_GLIBC)
target_compile_features(source_mathlib_base PRIVATE cxx_std_17)
set_target_properties(source_mathlib_base PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(source_mathlib_base PRIVATE -Wno-unused-parameter -Wno-unused-function)
endif()

add_executable(source-mathlib-spike main.cpp $<TARGET_OBJECTS:source_mathlib_base>)
target_include_directories(source-mathlib-spike PRIVATE
    "${SOURCE_ENGINE_ROOT}"
    "${SOURCE_ENGINE_ROOT}/common"
    "${SOURCE_ENGINE_ROOT}/public"
    "${SOURCE_ENGINE_ROOT}/public/tier0"
    "${SOURCE_ENGINE_ROOT}/public/mathlib"
)
target_compile_definitions(source-mathlib-spike PRIVATE MATHLIB_LIB POSIX GNUC LINUX _LINUX PLATFORM_GLIBC)
target_compile_features(source-mathlib-spike PRIVATE cxx_std_17)
set_target_properties(source-mathlib-spike PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(source-mathlib-spike PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()

# Temporary compatibility-source probe for the dependent-template issue found
# while compiling checkuv. The original Source tree is untouched. The copied
# /tmp file receives only standard 'this->' qualification for dependent names.
set(COMPAT_DIR "/data/data/com.termux/files/usr/tmp/studiomdl-checkuv-compat" CACHE PATH "Temporary checkuv compatibility probe sources")
if(EXISTS "${COMPAT_DIR}/studiomdl.h" AND EXISTS "${COMPAT_DIR}/checkuv.cpp")
    add_library(studiomdl_checkuv_compat_obj OBJECT "${COMPAT_DIR}/checkuv.cpp")
    target_include_directories(studiomdl_checkuv_compat_obj PRIVATE
        "${COMPAT_DIR}"
        "${SOURCE_ENGINE_ROOT}"
        "${SOURCE_ENGINE_ROOT}/common"
        "${SOURCE_ENGINE_ROOT}/public"
        "${SOURCE_ENGINE_ROOT}/public/tier0"
        "${SOURCE_ENGINE_ROOT}/public/mathlib"
        "${SOURCE_ENGINE_ROOT}/public/tier1"
        "${SOURCE_ENGINE_ROOT}/tier1"
        "${SOURCE_ENGINE_ROOT}/utils/studiomdl"
        "${SOURCE_ENGINE_ROOT}/utils/NvTriStripLib"
    )
    target_compile_definitions(studiomdl_checkuv_compat_obj PRIVATE POSIX GNUC LINUX _LINUX PLATFORM_GLIBC MATHLIB_LIB)
    target_compile_features(studiomdl_checkuv_compat_obj PRIVATE cxx_std_17)
    set_target_properties(studiomdl_checkuv_compat_obj PROPERTIES CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(studiomdl_checkuv_compat_obj PRIVATE -Wno-unused-parameter -Wno-unused-private-field)
    endif()

    add_executable(studiomdl-checkuv-spike checkuv_main.cpp checkuv_stubs.cpp
        $<TARGET_OBJECTS:studiomdl_checkuv_compat_obj>
        $<TARGET_OBJECTS:source_mathlib_base>)
    target_include_directories(studiomdl-checkuv-spike PRIVATE
        "${COMPAT_DIR}"
        "${SOURCE_ENGINE_ROOT}"
        "${SOURCE_ENGINE_ROOT}/common"
        "${SOURCE_ENGINE_ROOT}/public"
        "${SOURCE_ENGINE_ROOT}/public/tier0"
        "${SOURCE_ENGINE_ROOT}/public/mathlib"
        "${SOURCE_ENGINE_ROOT}/public/tier1"
        "${SOURCE_ENGINE_ROOT}/tier1"
        "${SOURCE_ENGINE_ROOT}/utils/studiomdl")
    target_compile_definitions(studiomdl-checkuv-spike PRIVATE POSIX GNUC LINUX _LINUX PLATFORM_GLIBC MATHLIB_LIB)
    target_compile_features(studiomdl-checkuv-spike PRIVATE cxx_std_17)
    set_target_properties(studiomdl-checkuv-spike PROPERTIES CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(studiomdl-checkuv-spike PRIVATE -Wno-unused-parameter -Wno-unused-private-field)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME source-mathlib-smoke COMMAND source-mathlib-spike)
    if(TARGET studiomdl-checkuv-spike)
        add_test(NAME source-checkuv-smoke COMMAND studiomdl-checkuv-spike)
    endif()
endif()

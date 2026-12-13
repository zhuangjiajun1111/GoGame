cmake_minimum_required(VERSION 3.18)
project(ggplayer C CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O2 -fno-exceptions -fno-rtti")

# NDK 自带的 native_app_glue：把 Java 的 NativeActivity 和 android_main 粘起来
add_library(native_app_glue STATIC
    ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC
    ${ANDROID_NDK}/sources/android/native_app_glue)

# 引擎本体：所有 ggs_*.cpp（不含 Win32 的 main.cpp / hal_win32.cpp）
file(GLOB ENGINE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src/ggs_*.cpp)

add_library(ggplayer SHARED android_main.cpp ${ENGINE_SRC})
target_include_directories(ggplayer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)

# 必须显式导出 ANativeActivity_onCreate，否则 NativeActivity 找不到入口
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -u ANativeActivity_onCreate")

target_link_libraries(ggplayer android native_app_glue EGL GLESv2 log m)

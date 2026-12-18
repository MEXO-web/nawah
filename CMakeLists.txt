cmake_minimum_required(VERSION 3.18)
project(nawah CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(main SHARED
    engine/main.cpp
    engine/platform/PlatformFactory.cpp
    engine/platform/android/AndroidPlatform.cpp
    engine/render/Shader.cpp
    engine/render/Mesh.cpp
    engine/render/Camera.cpp
    engine/render/Renderer.cpp
    engine/scene/Scene.cpp
)

target_include_directories(main PRIVATE engine)

find_library(log-lib log)
find_library(android-lib android)
find_library(egl-lib EGL)
find_library(gles-lib GLESv3)

target_link_libraries(main
    ${log-lib}
    ${android-lib}
    ${egl-lib}
    ${gles-lib}
)

# android_native_app_glue ships with the NDK and has to be built in.
add_library(native_app_glue STATIC
    ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(main PRIVATE ${ANDROID_NDK}/sources/android/native_app_glue)
target_link_libraries(main native_app_glue)

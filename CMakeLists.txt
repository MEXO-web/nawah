cmake_minimum_required(VERSION 3.18)
project(nawah CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Sources shared by every platform. The renderer, the scene and the loop are the
# same everywhere; only the platform file changes.
set(NAWAH_CORE
    engine/main.cpp
    engine/platform/PlatformFactory.cpp
    engine/render/Shader.cpp
    engine/render/Mesh.cpp
    engine/render/Camera.cpp
    engine/render/Renderer.cpp
    engine/scene/Scene.cpp
)

if(EMSCRIPTEN)

    # Web build: WebGL2 is the browser's OpenGL ES 3, so the core is untouched.
    add_executable(nawah_web ${NAWAH_CORE} engine/platform/web/WebPlatform.cpp)
    target_include_directories(nawah_web PRIVATE engine)
    set_target_properties(nawah_web PROPERTIES SUFFIX ".html")

    target_link_options(nawah_web PRIVATE
        -sMIN_WEBGL_VERSION=2
        -sMAX_WEBGL_VERSION=2
        -sALLOW_MEMORY_GROWTH=1
        # One self-contained pair of files, so the download works from a phone.
        -sSINGLE_FILE=1
        # The browser cannot block inside a while loop, so the frame loop yields
        # once per pass. Asyncify makes that possible without touching main.cpp.
        -sASYNCIFY=1
        --shell-file=${CMAKE_CURRENT_SOURCE_DIR}/engine/platform/web/shell.html
    )

else()

    # Android build: an EGL window surface and a GL ES 3 context.
    # Gradle passes the NDK path as ANDROID_NDK; plain cmake passes CMAKE_ANDROID_NDK.
    if(NOT ANDROID_NDK)
        set(ANDROID_NDK ${CMAKE_ANDROID_NDK})
    endif()
    add_library(main SHARED ${NAWAH_CORE} engine/platform/android/AndroidPlatform.cpp)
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

endif()

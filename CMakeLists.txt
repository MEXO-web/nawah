cmake_minimum_required(VERSION 3.18)
project(nawah C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Lua 5.4, vendored: the scripting layer is part of the engine, not a dependency
# to find on the machine. Plain ISO C, no LUA_USE_* defines, so the same sources
# build for the desktop, for Android and for WebAssembly.
file(GLOB NAWAH_LUA_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/engine/third_party/lua/*.c)
add_library(nawah_lua STATIC ${NAWAH_LUA_SOURCES})
target_include_directories(nawah_lua PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine/third_party/lua)

# Jolt, vendored for the same reason Lua is: the collision world is part of the
# engine, not a dependency to find on the machine, and the same sources build for
# the desktop, for Android and for WebAssembly. Its GPU compute backends are left
# out - nothing here computes on the GPU - and so are the shader sources, which
# are not C++ and have nothing to compile.
option(NAWAH_PHYSICS "build the collision world behind the physical mode" ON)

if(NAWAH_PHYSICS)
    file(GLOB_RECURSE NAWAH_JOLT_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/engine/third_party/jolt/Jolt/*.cpp)
    list(FILTER NAWAH_JOLT_SOURCES EXCLUDE REGEX "/Compute/(VK|DX12|WGPU|Metal)/")
    list(FILTER NAWAH_JOLT_SOURCES EXCLUDE REGEX "/Shaders/")
    add_library(nawah_jolt STATIC ${NAWAH_JOLT_SOURCES})
    target_include_directories(nawah_jolt PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine/third_party/jolt)
    # Jolt's own build uses Jolt.h as a precompiled header; without it every file
    # re-parses the same headers and a cold build costs minutes instead of seconds.
    target_precompile_headers(nawah_jolt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/engine/third_party/jolt/Jolt/Jolt.h)
endif()

# Sources shared by every platform. The renderer, the scene and the loop are the
# same everywhere; only the platform file changes.
set(NAWAH_CORE
    engine/main.cpp
    engine/api/NawahCamera.cpp
    engine/place/Placer.cpp
    engine/place/PieceCatalogue.cpp
    engine/place/SelectionLabel.cpp
    engine/place/StreetFile.cpp
    engine/platform/PlatformFactory.cpp
    engine/asset/Json.cpp
    engine/asset/Gltf.cpp
    engine/render/Shader.cpp
    engine/render/Texture.cpp
    engine/render/VertexBuffer.cpp
    engine/render/Mesh.cpp
    engine/render/Model.cpp
    engine/render/Camera.cpp
    engine/render/Renderer.cpp
    engine/render/Environment.cpp
    engine/render/Water.cpp
    engine/scene/Scene.cpp
    engine/scene/SceneFile.cpp
    engine/scene/CameraPath.cpp
    engine/script/Script.cpp
    engine/physics/PhysicsWorld.cpp
    engine/third_party/stb_image_impl.cpp
)

# The tests run on the machine that builds, with ctest. They are plain C++ that
# calls the engine's own functions - the placement queue, the cursor step, the
# building rule - so a change that brings a fault back fails here.
enable_testing()

if(EMSCRIPTEN)

    # Web build: WebGL2 is the browser's OpenGL ES 3, so the core is untouched.
    add_executable(nawah_web ${NAWAH_CORE} engine/platform/web/WebPlatform.cpp)
    target_include_directories(nawah_web PRIVATE engine)
    target_link_libraries(nawah_web PRIVATE nawah_lua)
    if(NAWAH_PHYSICS)
        target_link_libraries(nawah_web PRIVATE nawah_jolt)
        target_compile_definitions(nawah_web PRIVATE NAWAH_PHYSICS=1)
    endif()
    set_target_properties(nawah_web PROPERTIES SUFFIX ".html" OUTPUT_NAME "index")

    # The page opens the kit scene: 8 MB of files, which a phone downloads in a
    # few seconds. The packed corner is 8 MB plus a 75 MB scan, so it stays the
    # desktop default; the page can still ask for it with ?scene=.
    # Which scene the page opens. A build-time constant, so checking a different
    # scene used to mean editing this file; it is a cache variable now, and a
    # second build directory can open another scene without touching the source.
    set(NAWAH_DEFAULT_SCENE "scenes/empty.nawah" CACHE STRING "scene the web page opens")
    target_compile_definitions(nawah_web PRIVATE
        "NAWAH_DEFAULT_SCENE=\"${NAWAH_DEFAULT_SCENE}\"")

    target_link_options(nawah_web PRIVATE
        -sMIN_WEBGL_VERSION=2
        -sMAX_WEBGL_VERSION=2
        -sALLOW_MEMORY_GROWTH=1
        # iOS Safari refuses a WebAssembly.Memory whose declared maximum is over
        # its own cap, and the refusal arrives as a failed instantiation, which
        # is a blank page. The default here was 2 GB. This build needs tens of
        # megabytes for the kit scene, so 512 MB leaves room and asks for
        # nothing a phone will not give.
        -sMAXIMUM_MEMORY=536870912
        # The browser cannot block inside a while loop, so the frame loop yields
        # once per pass. Asyncify makes that possible without touching main.cpp.
        -sASYNCIFY=1
        # Jolt steps the world through its own job system, and the job that finds
        # contacts and builds them needs more stack than the 64 KB Emscripten
        # gives by default: with one dynamic body the stack ran out inside
        # JPH::PhysicsSystem::ProcessBodyPair and the trap surfaced later, in
        # whatever function happened to run next, as a memory-access error. A
        # build with the stack check on says it plainly (64 KB fails, 128 KB holds
        # six dynamic bodies). Half a megabyte is 0.1% of the 512 MB ceiling and
        # leaves room for a street full of pieces.
        -sSTACK_SIZE=524288
        # Reading the .glb and the scene file is a plain HTTP GET from the page.
        -sFETCH=1
        -sENVIRONMENT=web
        -sEXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString,stringToUTF8,callMain
        # The engine must not exist until a person asks for the workspace: the
        # tour and the launcher are plain DOM. MODULARIZE gives the page a
        # factory instead of a script that starts itself, and INVOKE_RUN=0
        # keeps main() until the page calls it.
        -sMODULARIZE=1
        -sEXPORT_NAME=NawahModule
        -sINVOKE_RUN=0
        -O2
        --shell-file=${CMAKE_CURRENT_SOURCE_DIR}/engine/platform/web/shell.html
    )
    # index.html is the shell with the module glued on, and it is produced by the
    # link. Without this, editing shell.html changes nothing: the link does not
    # know it is an input, index.html keeps its old bytes, and a publish ships the
    # previous page while every module beside it is new.
    set_property(TARGET nawah_web APPEND PROPERTY LINK_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/platform/web/shell.html)


elseif(ANDROID)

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

    if(NAWAH_PHYSICS)
        target_link_libraries(main nawah_jolt)
        target_compile_definitions(main PRIVATE NAWAH_PHYSICS=1)
    endif()

    target_link_libraries(main
        nawah_lua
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

    # ANativeActivity_onCreate is the entry point the system looks up by name when
    # the activity starts. Nothing in this library calls it, so the linker drops
    # the object that defines it and the app dies on launch with
    # "undefined symbol: ANativeActivity_onCreate". -u keeps it.
    target_link_options(main PRIVATE "-Wl,--undefined=ANativeActivity_onCreate")

else()

    # Offscreen build for a development machine: EGL with no window, frames read
    # back to disk. This is how the C++ is checked without a browser or a phone.
    add_executable(nawah_native ${NAWAH_CORE} engine/platform/native/NativePlatform.cpp)

    # The leak census: create and destroy a renderer in a loop and count live GL
    # names between cycles. It brings its own main, so it builds the engine core
    # without engine/main.cpp.
    set(NAWAH_ENGINE ${NAWAH_CORE})
    list(REMOVE_ITEM NAWAH_ENGINE engine/main.cpp)
    add_executable(nawah_leakloop tools/leakloop.cpp ${NAWAH_ENGINE})
    target_include_directories(nawah_leakloop PRIVATE engine engine/third_party/khronos)
    target_link_libraries(nawah_leakloop PRIVATE nawah_lua)
    target_include_directories(nawah_native PRIVATE engine engine/third_party/khronos)
    target_link_libraries(nawah_native PRIVATE nawah_lua)
    target_compile_definitions(nawah_native PRIVATE NAWAH_NATIVE)
    if(NAWAH_PHYSICS)
        target_link_libraries(nawah_native PRIVATE nawah_jolt)
        target_link_libraries(nawah_leakloop PRIVATE nawah_jolt)
        target_compile_definitions(nawah_native PRIVATE NAWAH_PHYSICS=1)
        target_compile_definitions(nawah_leakloop PRIVATE NAWAH_PHYSICS=1)
    endif()

    # The tests need no window, no GL driver and no assets: they call the
    # decisions, not the drawing.
    add_executable(nawah_tests tests/test_placement.cpp engine/place/Placer.cpp)
    target_include_directories(nawah_tests PRIVATE engine)
    add_test(NAME placement COMMAND nawah_tests)

    # The texture path rule: containment, on its own, without a scene.
    add_executable(nawah_paths_tests tests/test_paths.cpp engine/asset/Gltf.cpp engine/asset/Json.cpp)
    target_include_directories(nawah_paths_tests PRIVATE engine)
    add_test(NAME paths COMMAND nawah_paths_tests)

    # The collision world: a crate falls, lands, is pushed and stops. Plain C++
    # against the engine's own physics header, no window and no GL.
    if(NAWAH_PHYSICS)
        add_executable(nawah_physics_tests tests/test_physics.cpp engine/physics/PhysicsWorld.cpp)
        target_include_directories(nawah_physics_tests PRIVATE engine)
        target_link_libraries(nawah_physics_tests PRIVATE nawah_jolt)
        target_compile_definitions(nawah_physics_tests PRIVATE NAWAH_PHYSICS=1)
        add_test(NAME physics COMMAND nawah_physics_tests)
    endif()

    # The scene's own text format: what it reads, what it refuses, and the line
    # it names when it refuses. No window, no GL, no assets.
    add_executable(nawah_scene_tests tests/test_scene_file.cpp engine/scene/SceneFile.cpp)
    # SceneFile.h reaches the renderer's Sky struct, which reaches Mesh.h, which
    # includes GLES3/gl3.h. The tests never call a GL function; the header is the
    # only thing that needs to be found, and the repo carries it.
    target_include_directories(nawah_scene_tests PRIVATE engine engine/third_party/khronos)
    add_test(NAME scene_file COMMAND nawah_scene_tests)

    # The editor's own decisions: the label the engine builds for the piece it
    # placed, the catalogue the bar is built from, and a saved street read back.
    # No window, no GL, no assets: they call the functions the app calls.
    add_executable(nawah_editor_tests tests/test_editor.cpp
                   engine/place/PieceCatalogue.cpp
                   engine/place/SelectionLabel.cpp
                   engine/place/StreetFile.cpp
                   engine/asset/Json.cpp)
    target_include_directories(nawah_editor_tests PRIVATE engine)
    add_test(NAME editor COMMAND nawah_editor_tests)

    # The editor's command table and console are plain Java with no Android in
    # them, so they are tested on the build machine too — but only where a JDK is
    # there to compile them. Absent a JDK the suite is skipped, never silently
    # green: the script exits non-zero if javac is missing.
    find_package(Java COMPONENTS Development)
    if(Java_FOUND)
        get_filename_component(nawah_java_bin "${Java_JAVA_EXECUTABLE}" DIRECTORY)
        get_filename_component(nawah_java_home "${nawah_java_bin}" DIRECTORY)
        add_test(NAME commands
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/java/run.sh)
        set_tests_properties(commands PROPERTIES
                             ENVIRONMENT "JAVA_HOME=${nawah_java_home}")
    endif()

    # Both editor suites read fixtures by relative path (tests/fixtures), so they
    # run from the source tree, not from the build directory. Without this they
    # report three false failures that have nothing to do with the code.
    set_tests_properties(editor PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

    # Mesa on a bare machine ships versioned libraries without the -dev symlinks.
    find_library(EGL_LIBRARY NAMES EGL libEGL.so.1)
    find_library(GLES_LIBRARY NAMES GLESv2 libGLESv2.so.2)
    if(NOT EGL_LIBRARY OR NOT GLES_LIBRARY)
        message(FATAL_ERROR "EGL or GLESv2 not found: install libegl1 and libgles2 (or mesa)")
    endif()
    target_link_libraries(nawah_native PRIVATE ${EGL_LIBRARY} ${GLES_LIBRARY})
    target_link_libraries(nawah_leakloop PRIVATE ${EGL_LIBRARY} ${GLES_LIBRARY})

endif()

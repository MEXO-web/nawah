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

elseif(WIN32)

    # Windows build: a Win32 window and an OpenGL ES 3 context from ANGLE, which
    # translates the renderer's GL ES 3 calls onto Direct3D 11. Windows ships no
    # GL ES driver of its own, so ANGLE is not a convenience here: without it the
    # shaders (#version 300 es) have nothing to run on.
    #
    # ANGLE is not vendored. It is a Chromium-sized dependency whose build is
    # hours of work, so the folder is pointed at instead:
    #   NAWAH_ANGLE_DIR/bin/libEGL.dll, libGLESv2.dll
    #   NAWAH_ANGLE_DIR/lib/libEGL.a, libGLESv2.a  (mingw, made by dlltool)
    # engine/platform/windows/README.md says where to get a build of it and how
    # to make the import libraries.
    set(NAWAH_ANGLE_DIR "" CACHE PATH "ANGLE runtime directory (bin/libEGL.dll, lib/libEGL.a)")

    # PlatformFactory.cpp has no Windows branch and would build the null
    # platform, so this target leaves it out and the platform file defines
    # CreatePlatform() itself. Leaving the factory untouched is what keeps this
    # branch to one file of new code.
    set(NAWAH_CORE_WINDOWS ${NAWAH_CORE})
    list(REMOVE_ITEM NAWAH_CORE_WINDOWS engine/platform/PlatformFactory.cpp)

    add_executable(nawah_windows ${NAWAH_CORE_WINDOWS} engine/platform/windows/WindowsPlatform.cpp)
    target_include_directories(nawah_windows PRIVATE engine engine/third_party/khronos)
    target_link_libraries(nawah_windows PRIVATE nawah_lua user32 gdi32 shell32)
    # The Win32 side is Unicode: a scene path or a model name with Arabic in it
    # has to reach a wide API, and a build that leaves the TCHAR macros narrow
    # hands char pointers to ...W calls.
    target_compile_definitions(nawah_windows PRIVATE UNICODE _UNICODE)
    if(MINGW)
        # A mingw link pulls the C++ runtime in as DLLs by default, and a folder
        # that needs libc++.dll to start is a folder that will not start. Static,
        # so the only DLLs beside the exe are ANGLE's own.
        target_link_options(nawah_windows PRIVATE -static)
    endif()

    # The Windows build opens the plain floor by default: it is 1 KB of scene
    # plus two small models, which is what a first launch on a new machine should
    # cost. -DNAWAH_DEFAULT_SCENE=scenes/city-street.nawah opens another one, and
    # a .nawah path on the command line wins over both.
    set(NAWAH_DEFAULT_SCENE "scenes/empty.nawah" CACHE STRING "scene the Windows build opens")
    target_compile_definitions(nawah_windows PRIVATE
        "NAWAH_DEFAULT_SCENE=\"${NAWAH_DEFAULT_SCENE}\"")

    if(NAWAH_PHYSICS)
        target_link_libraries(nawah_windows PRIVATE nawah_jolt)
        target_compile_definitions(nawah_windows PRIVATE NAWAH_PHYSICS=1)
    endif()

    if(NAWAH_ANGLE_DIR)
        # mingw links the .a dlltool makes from the DLL; MSVC links the .lib that
        # ships beside it. Either name is taken, in that order.
        set(NAWAH_ANGLE_LIBS "")
        foreach(angle_library EGL GLESv2)
            set(angle_import "")
            foreach(angle_name lib${angle_library}.a lib${angle_library}.dll.a
                              lib${angle_library}.dll.lib lib${angle_library}.lib)
                if(EXISTS "${NAWAH_ANGLE_DIR}/lib/${angle_name}")
                    set(angle_import "${NAWAH_ANGLE_DIR}/lib/${angle_name}")
                    break()
                endif()
            endforeach()
            if(angle_import STREQUAL "")
                message(FATAL_ERROR
                    "NAWAH_ANGLE_DIR is ${NAWAH_ANGLE_DIR} but its lib/ holds no import "
                    "library for ${angle_library}. See engine/platform/windows/README.md")
            endif()
            list(APPEND NAWAH_ANGLE_LIBS "${angle_import}")
        endforeach()
        target_link_libraries(nawah_windows PRIVATE ${NAWAH_ANGLE_LIBS})

        # Windows resolves these at load time, and an ANGLE missing from the
        # folder is not a broken frame: it is a program that will not start.
        foreach(angle_dll libEGL.dll libGLESv2.dll d3dcompiler_47.dll)
            if(EXISTS "${NAWAH_ANGLE_DIR}/bin/${angle_dll}")
                add_custom_command(TARGET nawah_windows POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                            "${NAWAH_ANGLE_DIR}/bin/${angle_dll}"
                            "$<TARGET_FILE_DIR:nawah_windows>")
            endif()
        endforeach()
    else()
        message(WARNING
            "NAWAH_ANGLE_DIR is not set: nawah_windows will compile but not link. "
            "See engine/platform/windows/README.md")
    endif()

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

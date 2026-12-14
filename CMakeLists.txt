# Flight Deck: Pacific carrier flight sim. Two front ends share the simulation:
#   - Godot 4.8 (C++ GDExtension, no GDScript): the release build today
#   - Foundry (Vulkan, Windows; runs on Linux under Proton): the port in progress, src/foundry
#
#   Linux:    cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
#   Windows:  cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build-win -j
#             (or open this folder in Visual Studio / CLion with MSVC)
#   Foundry only (Windows / MinGW, needs the thirdparty/foundry submodule):
#             cmake -B build-fd -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DFD_GODOT=OFF
#             cmake --build build-fd -j --target FlightDeck-Foundry
#
# The extension library is written to project/bin/, where project/flight_deck.gdextension expects it.
cmake_minimum_required(VERSION 3.17)
project(flight_deck LANGUAGES C CXX)

option(FD_GODOT "Build the Godot front end (GDExtension)" ON)
set(FD_FOUNDRY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/foundry" CACHE PATH "Foundry engine source (the submodule)")
if(WIN32 AND EXISTS "${FD_FOUNDRY_DIR}/CMakeLists.txt")
    set(FD_FOUNDRY_DEFAULT ON)
else()
    set(FD_FOUNDRY_DEFAULT OFF)
endif()
option(FD_FOUNDRY "Build the Foundry front end (Windows)" ${FD_FOUNDRY_DEFAULT})

if(FD_GODOT)
    set(GODOTCPP_API_VERSION "4.8" CACHE STRING "Godot API the extension is built against")
    if(NOT GODOTCPP_TARGET)
        set(GODOTCPP_TARGET "template_debug" CACHE STRING "template_debug | template_release | editor")
    endif()
    add_subdirectory(thirdparty/godot-cpp EXCLUDE_FROM_ALL)
endif()

# ---- the simulation: plain C++20, no Godot dependency (flight model, damage model, ships, AI, missions) ----
file(GLOB SIM_SOURCES CONFIGURE_DEPENDS src/sim/*.cpp)
add_library(fd_sim STATIC ${SIM_SOURCES})
target_include_directories(fd_sim PUBLIC src/sim)
set_target_properties(fd_sim PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(fd_sim PRIVATE /W3)
else()
    target_compile_options(fd_sim PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
endif()

# ---- shared by the front ends: game state and the camera rig (no engine types) ----
file(GLOB SHARED_SOURCES CONFIGURE_DEPENDS src/shared/*.cpp)
add_library(fd_shared STATIC ${SHARED_SOURCES})
target_include_directories(fd_shared PUBLIC src/shared)
target_link_libraries(fd_shared PUBLIC fd_sim)
set_target_properties(fd_shared PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)

if(FD_GODOT)
    # ---- the GDExtension: Godot front end (scene, models, camera, HUD, input, effects) ----
    file(GLOB GAME_SOURCES CONFIGURE_DEPENDS src/game/*.cpp src/game/*.hpp)
    add_library(flight_deck SHARED ${GAME_SOURCES})
    target_link_libraries(flight_deck PRIVATE godot-cpp fd_shared)
    get_target_property(GODOTCPP_SUFFIX godot-cpp GODOTCPP_SUFFIX)
    set(FD_BIN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/project/bin/")
    set_target_properties(flight_deck PROPERTIES
        CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON
        LIBRARY_OUTPUT_DIRECTORY "$<1:${FD_BIN_DIR}>" RUNTIME_OUTPUT_DIRECTORY "$<1:${FD_BIN_DIR}>"
        PREFIX "lib" OUTPUT_NAME "flight_deck${GODOTCPP_SUFFIX}")
    if(MINGW)
        target_link_options(flight_deck PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()

# ---- the Foundry front end: FlightDeck-Foundry.exe ----
if(FD_FOUNDRY)
    set(FOUNDRY_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${FD_FOUNDRY_DIR}" foundry EXCLUDE_FROM_ALL)
    file(GLOB FOUNDRY_FE_SOURCES CONFIGURE_DEPENDS src/foundry/*.cpp)
    # the version (for the updater and the menu) comes from the Godot project, like the Godot build's
    file(STRINGS project/project.godot FD_VERSION_LINE REGEX "^config/version=")
    string(REGEX REPLACE "^config/version=\"([^\"]*)\".*" "\\1" FD_VERSION "${FD_VERSION_LINE}")
    string(REGEX MATCHALL "[0-9]+" FD_VPARTS "${FD_VERSION}.0.0.0")
    list(GET FD_VPARTS 0 FD_V1)
    list(GET FD_VPARTS 1 FD_V2)
    list(GET FD_VPARTS 2 FD_V3)
    set(FD_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/flightdeck.ico")
    configure_file(src/foundry/FlightDeck.rc.in ${CMAKE_CURRENT_BINARY_DIR}/FlightDeck-Foundry.rc @ONLY)
    if(MINGW)
        enable_language(RC)
        list(APPEND FOUNDRY_FE_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/FlightDeck-Foundry.rc)
    endif()
    add_executable(FlightDeck-Foundry ${FOUNDRY_FE_SOURCES})
    target_link_libraries(FlightDeck-Foundry PRIVATE fd_shared foundry_compat winhttp)
    target_compile_definitions(FlightDeck-Foundry PRIVATE FD_VERSION="${FD_VERSION}")
    set_target_properties(FlightDeck-Foundry PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    option(FD_FOUNDRY_CONSOLE "Keep a console window (stdout) for the Foundry build" OFF)
    if(MINGW)
        target_link_options(FlightDeck-Foundry PRIVATE -static -static-libgcc -static-libstdc++
                            $<IF:$<BOOL:${FD_FOUNDRY_CONSOLE}>,-mconsole,-mwindows>)
    endif()
endif()

# ---- native tests for the simulation ----
option(FD_BUILD_TESTS "Build the native simulation tests" ON)
if(FD_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
    add_executable(fd_sim_tests tests/sim_tests.cpp)
    target_link_libraries(fd_sim_tests PRIVATE fd_sim)
    set_target_properties(fd_sim_tests PROPERTIES CXX_STANDARD 20)
    add_executable(fd_shared_tests tests/shared_tests.cpp)
    target_link_libraries(fd_shared_tests PRIVATE fd_shared)
    set_target_properties(fd_shared_tests PROPERTIES CXX_STANDARD 20)
    # geometry dump for the Blender model builder: cmake --build build --target fd_dump && ./build/fd_dump blender/specs.json
    add_executable(fd_dump tools/fd_dump.cpp)
    target_link_libraries(fd_dump PRIVATE fd_sim)
    set_target_properties(fd_dump PROPERTIES CXX_STANDARD 20)
    # sound check: renders scripted scenarios to WAV files: cmake --build build --target fd_sound && ./build/fd_sound out_dir
    add_executable(fd_sound tools/fd_sound.cpp)
    target_link_libraries(fd_sound PRIVATE fd_shared)
    set_target_properties(fd_sound PROPERTIES CXX_STANDARD 20)
endif()

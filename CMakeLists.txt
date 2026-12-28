cmake_minimum_required(VERSION 3.20)
project(BreathOfFire3Recomp C CXX)

# This project never uses recomp-ui. The launcher is the Companion Launcher.
set(PSX_RECOMP_UI OFF CACHE BOOL "Never used in this project" FORCE)

set(PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp" CACHE PATH "Shared engine")
include("${PSXRECOMP_ROOT}/cmake/PsxTitle.cmake")
if(PSX_TITLE_MANIFEST MATCHES "title_([a-z]+)\\.toml$")   # the toolkit knows one name for the list of disc-loaded code; the Japanese and the French game have their own
    set(BOF3_REGION "${CMAKE_MATCH_1}")
    macro(bof3_region_profile _name _access _value)
        if("${_access}" STREQUAL "MODIFIED_ACCESS" AND "${_value}" MATCHES "/aot/overlays.json$")
            set(${_name} "${CMAKE_CURRENT_SOURCE_DIR}/aot/overlays_${BOF3_REGION}.json")
        endif()
    endmacro()
    variable_watch(PSXOS_PROFILE bof3_region_profile)
endif()
if(BOF3_PROFILE)      # tools/build.py --profile: the counts are not a file the build watches, so their hash makes new ones a new build
    add_compile_definitions(BOF3_PROFILE_${BOF3_PROFILE})
endif()
psxrecomp_add_title()
if(ANDROID)                                       # inside the library, calls and variables are reached directly, not through its table of names
    target_compile_options(psx-runtime PRIVATE -fno-semantic-interposition -fvisibility=hidden $<$<COMPILE_LANGUAGE:CXX>:-fvisibility-inlines-hidden>)
    # The app holds two games. .NET loads every library that shows a JNI_OnLoad when a process starts; without it, GameActivity.java
    # loads the one that is played.
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/hide.map" "{ global: *; local: JNI_OnLoad; };\n")
    target_link_options(psx-runtime PRIVATE -Wl,-Bsymbolic "-Wl,--version-script,${CMAKE_CURRENT_BINARY_DIR}/hide.map")
endif()

# The one list of options, for the in-game settings. The launcher reads the same file.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(_options "${CMAKE_CURRENT_BINARY_DIR}/options/bof3_options.inc")
add_custom_command(OUTPUT "${_options}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_options.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/options/options.json" "${_options}"
    DEPENDS options/options.json tools/gen_options.py VERBATIM)
set_property(SOURCE src/bof3_options.cpp APPEND PROPERTY OBJECT_DEPENDS "${_options}")
set_property(SOURCE src/bof3_options.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/options")

# SDL3.dll for the launcher. The game has SDL3 inside its own program, so the launcher's Controller page would find no
# SDL3 and list no controller. This puts that same SDL3 into a DLL beside the game.
if(WIN32)
    get_target_property(_sdl3 SDL3::SDL3-static IMPORTED_LOCATION)
endif()
if(WIN32 AND NOT _sdl3)
    get_target_property(_sdl3 SDL3::SDL3-static IMPORTED_LOCATION_RELEASE)
endif()
if(WIN32 AND _sdl3 AND NOT TARGET SDL3::SDL3-shared)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sdl3_dll.c" "/* empty: the library is the static SDL3, linked whole */\n")
    add_library(bof3_sdl3_dll SHARED "${CMAKE_CURRENT_BINARY_DIR}/sdl3_dll.c")
    target_link_options(bof3_sdl3_dll PRIVATE -Wl,--whole-archive "${_sdl3}" -Wl,--no-whole-archive -Wl,--export-all-symbols -s)
    target_link_libraries(bof3_sdl3_dll PRIVATE SDL3::SDL3-static)
    set_target_properties(bof3_sdl3_dll PROPERTIES OUTPUT_NAME SDL3 PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sdl3_dll")
    add_dependencies(psx-runtime bof3_sdl3_dll)
endif()
if(UNIX AND NOT APPLE AND TARGET SDL3-static)       # the same on Linux, where the build made SDL3 itself
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sdl3_so.c" "/* empty: the library is the static SDL3, linked whole */\n")
    set_target_properties(SDL3-static PROPERTIES POSITION_INDEPENDENT_CODE ON)
    add_library(bof3_sdl3_so SHARED "${CMAKE_CURRENT_BINARY_DIR}/sdl3_so.c")
    target_link_options(bof3_sdl3_so PRIVATE -Wl,--whole-archive "$<TARGET_FILE:SDL3-static>" -Wl,--no-whole-archive -s)
    target_link_libraries(bof3_sdl3_so PRIVATE SDL3-static)
    set_target_properties(bof3_sdl3_so PROPERTIES OUTPUT_NAME SDL3 SOVERSION 0
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(psx-runtime bof3_sdl3_so)
endif()

# RetroAchievements: the official library, and requests over the system's own HTTPS.
file(STRINGS VERSION _version LIMIT_COUNT 1)
file(GLOB _rcheevos third_party/rcheevos/src/*.c third_party/rcheevos/src/rapi/*.c third_party/rcheevos/src/rcheevos/*.c
     third_party/rcheevos/src/rhash/md5.c)
add_library(bof3_rcheevos STATIC ${_rcheevos} src/achievements/ra_http.c)
target_include_directories(bof3_rcheevos PUBLIC third_party/rcheevos/include PRIVATE third_party/rcheevos/src)
target_compile_options(bof3_rcheevos PRIVATE -w)
include(cmake/web.cmake)
if(WIN32)
    target_link_libraries(bof3_rcheevos PUBLIC winhttp)
else()
    target_compile_definitions(bof3_rcheevos PRIVATE BOF3_RA_CURL)
    target_link_libraries(bof3_rcheevos PUBLIC CURL::libcurl_static)
endif()
target_link_libraries(psx-runtime PRIVATE bof3_rcheevos CURL::libcurl_static bof3_yyjson ZLIB::ZLIB)      # the rest: Archipelago
if(WIN32)
    target_link_libraries(psx-runtime PRIVATE bcrypt crypt32)
else()
    target_link_libraries(psx-runtime PRIVATE mbedcrypto)
    set_property(SOURCE src/bof3_ap_net.c src/bof3_ws.c APPEND PROPERTY COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/src/bof3_port.h")
endif()
set_property(SOURCE src/bof3_ap_net.c src/bof3_ws.c APPEND PROPERTY COMPILE_DEFINITIONS BOF3_ARCHIPELAGO)
set_property(SOURCE src/bof3_achievements.cpp src/bof3_options.cpp src/bof3_playtest.cpp APPEND PROPERTY COMPILE_DEFINITIONS "BOF3_VERSION=\"${_version}\"")
if(WIN32)                                         # what Windows shows under Properties, Details
    string(REPLACE "." "," _numbers "${_version}.0")
    configure_file(cmake/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)
    target_sources(psx-runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
endif()

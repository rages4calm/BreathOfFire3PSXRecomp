# libcurl (curl licence, MIT-style) for Archipelago, and off Windows for RetroAchievements too; yyjson (MIT) for Archipelago's
# messages. Fetched at configure time, pinned by SHA-256 and built into the program. On Windows curl uses the system's own
# HTTPS. Elsewhere Mbed TLS 3.6 LTS (Apache-2.0) comes along, because distributions differ in which one they have; the
# certificates are the system's own, and none ship with the game.
include(FetchContent)
FetchContent_Declare(bof3_curl
    URL https://curl.se/download/curl-8.24.0.tar.xz
    URL_HASH SHA256=fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
if(WIN32)
    set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
else()
    FetchContent_Declare(mbedtls
        URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
        URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        EXCLUDE_FROM_ALL)
    foreach(_off ENABLE_PROGRAMS ENABLE_TESTING MBEDTLS_FATAL_WARNINGS GEN_FILES)
        set(${_off} OFF CACHE BOOL "" FORCE)
    endforeach()
    set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(mbedtls)
    foreach(_t mbedcrypto mbedx509 mbedtls)
        set_target_properties(${_t} PROPERTIES POSITION_INDEPENDENT_CODE ON)
        target_compile_options(${_t} PRIVATE -ffile-prefix-map=${mbedtls_SOURCE_DIR}=mbedtls)
        target_compile_definitions(${_t} PUBLIC MBEDTLS_THREADING_C MBEDTLS_THREADING_PTHREAD)
    endforeach()

    set(CURL_USE_MBEDTLS ON CACHE BOOL "" FORCE)
    set(MBEDTLS_INCLUDE_DIR ${mbedtls_SOURCE_DIR}/include CACHE PATH "" FORCE)
    set(MBEDTLS_LIBRARY mbedtls CACHE STRING "" FORCE)
    set(MBEDX509_LIBRARY mbedx509 CACHE STRING "" FORCE)
    set(MBEDCRYPTO_LIBRARY mbedcrypto CACHE STRING "" FORCE)
    set(HAVE_MBEDTLS_DES_CRYPT_ECB 1 CACHE INTERNAL "")   # not built yet when curl would test for it
    set(CURL_CA_BUNDLE none CACHE STRING "" FORCE)
    if(APPLE)                                     # one file there, not a folder
        set(CURL_CA_BUNDLE /etc/ssl/cert.pem CACHE STRING "" FORCE)
        set(CURL_CA_PATH none CACHE STRING "" FORCE)
    elseif(ANDROID)
        set(CURL_CA_PATH /system/etc/security/cacerts CACHE STRING "" FORCE)
    else()
        set(CURL_CA_PATH /etc/ssl/certs CACHE STRING "" FORCE)
    endif()
    set(CURL_CA_PATH_SET TRUE CACHE INTERNAL "")
endif()
foreach(_off BUILD_SHARED_LIBS BUILD_CURL_EXE BUILD_TESTING BUILD_LIBCURL_DOCS BUILD_MISC_DOCS ENABLE_CURL_MANUAL BUILD_EXAMPLES
        CURL_USE_OPENSSL CURL_USE_LIBPSL CURL_USE_LIBSSH2 CURL_USE_PKGCONFIG CURL_ZLIB CURL_BROTLI CURL_ZSTD USE_NGHTTP2 USE_LIBIDN2
        USE_WIN32_IDN CURL_DISABLE_WEBSOCKETS)
    set(${_off} OFF CACHE STRING "" FORCE)
endforeach()
foreach(_on BUILD_STATIC_LIBS CURL_DISABLE_INSTALL HTTP_ONLY CURL_DISABLE_COOKIES)
    set(${_on} ON CACHE BOOL "" FORCE)
endforeach()
FetchContent_MakeAvailable(bof3_curl)
find_package(ZLIB REQUIRED)

FetchContent_Declare(bof3_yyjson
    URL https://github.com/ibireme/yyjson/archive/refs/tags/0.13.0.tar.gz
    URL_HASH SHA256=34e0f62a2bc11ab20d601e8ca1cc2b2079503aa45119a19133d89d19b94a0fae
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)                           # only its one file is built, not its own project
FetchContent_MakeAvailable(bof3_yyjson)
add_library(bof3_yyjson STATIC ${bof3_yyjson_SOURCE_DIR}/src/yyjson.c)
target_include_directories(bof3_yyjson PUBLIC ${bof3_yyjson_SOURCE_DIR}/src)

# Their licences, for tools/package.py.
configure_file(${bof3_curl_SOURCE_DIR}/COPYING ${CMAKE_BINARY_DIR}/licenses/curl-LICENSE.txt COPYONLY)
configure_file(${bof3_yyjson_SOURCE_DIR}/LICENSE ${CMAKE_BINARY_DIR}/licenses/yyjson-LICENSE.txt COPYONLY)
if(NOT WIN32)
    configure_file(${mbedtls_SOURCE_DIR}/LICENSE ${CMAKE_BINARY_DIR}/licenses/mbedtls-LICENSE.txt COPYONLY)
endif()

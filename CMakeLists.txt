cmake_minimum_required(VERSION 3.20)

project(TinySurf VERSION 1.1.29 LANGUAGES C)

if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Windows)$")
  message(FATAL_ERROR "TinySurf supports Linux and Windows")
endif()

if(WIN32)
  if(NOT MINGW)
    message(FATAL_ERROR "The Windows build requires a MinGW-w64 toolchain")
  endif()
  enable_language(RC)
  add_compile_definitions(__USE_MINGW_ANSI_STDIO=1 WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

foreach(config RELEASE RELWITHDEBINFO MINSIZEREL)
  string(REPLACE "-DNDEBUG" "" CMAKE_C_FLAGS_${config} "${CMAKE_C_FLAGS_${config}}")
endforeach()
string(REPLACE "-O2" "-O3" CMAKE_C_FLAGS_RELWITHDEBINFO "${CMAKE_C_FLAGS_RELWITHDEBINFO}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(CheckIPOSupported)
check_ipo_supported(RESULT tinysurf_ipo_supported OUTPUT tinysurf_ipo_error LANGUAGES C)
if(NOT tinysurf_ipo_supported)
  message(WARNING "LTO is unavailable: ${tinysurf_ipo_error}")
endif()
foreach(config RELEASE RELWITHDEBINFO)
  if(NOT DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION_${config}
      AND NOT DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_${config} ${tinysurf_ipo_supported})
  endif()
endforeach()

include(GNUInstallDirs)

option(TINYSURF_USE_QUICKJS "JavaScript support (QuickJS-ng)" ON)
option(TINYSURF_FETCH_QUICKJS "Download and build QuickJS-ng if it is not installed" ON)
set(TINYSURF_QUICKJS_COMMIT "a36054a06bd66be22fc1d138e8b9a33791d8ac7e" CACHE STRING "QuickJS-ng commit to build when not installed")
set(TINYSURF_QUICKJS_COMMIT_SHA256 "8bf3c125700e8a8d650d7528aeddef9e656b7d03267526583dcb5e8a61270b28" CACHE STRING "SHA256 of the QuickJS-ng commit archive")
option(TINYSURF_USE_WEBP "WebP image support" ON)
option(TINYSURF_USE_JPEGXL "JPEG XL image support" OFF)
option(TINYSURF_USE_HARU_PDF "PDF export (libharu)" OFF)
option(TINYSURF_FS_BACKING_STORE "Disc cache backing store" ON)
option(TINYSURF_USE_SANITIZERS "Build with ASan and UBSan" OFF)
option(TINYSURF_RECOVER_SANITIZERS "Continue after sanitizer errors" ON)
option(TINYSURF_BUILD_GTK "Build the GTK frontend" ON)
option(TINYSURF_BUILD_SDL "Also build the lightweight SDL3 frontend" OFF)
option(TINYSURF_BUILD_HEADLESS "Also build the headless frontend for automated testing" ON)
option(BUILD_TESTING "Build the unit tests (requires check)" ON)

set(TINYSURF_LOG_LEVEL "VERBOSE" CACHE STRING "Compiled-in log level")
set(TINYSURF_BUILTIN_LOG_FILTER "(level:WARNING || cat:jserrors)" CACHE STRING "Default log filter")
set(TINYSURF_BUILTIN_VERBOSE_FILTER "(level:VERBOSE || cat:jserrors)" CACHE STRING "Verbose log filter")
if(WIN32)
  set(tinysurf_res_path "${CMAKE_BINARY_DIR}/src/gen/resources/:${CMAKE_INSTALL_FULL_DATADIR}/tinysurf/")
else()
  set(tinysurf_res_path "${CMAKE_INSTALL_FULL_DATADIR}/tinysurf/:${CMAKE_BINARY_DIR}/src/gen/resources/:./src/frontends/gtk/res/")
endif()
set(tinysurf_ua_format "Mozilla/5.0 (%s; rv:140.0) Gecko/20100101 Firefox/%d.%d")
if(TINYSURF_UA_FORMAT_STRING STREQUAL "Mozilla/5.0 (%s) TinySurf/%d.%d")
  unset(TINYSURF_UA_FORMAT_STRING CACHE)
endif()
set(TINYSURF_UA_FORMAT_STRING "${tinysurf_ua_format}" CACHE STRING "User agent format")
set(TINYSURF_HOMEPAGE "https://html.duckduckgo.com/" CACHE STRING "Default homepage")
set(TINYSURF_GTK_RES_PATH "${tinysurf_res_path}" CACHE STRING "Resource search path")
set(TINYSURF_HOST_C_COMPILER "" CACHE FILEPATH "C compiler for build-time tools when cross compiling")
set(TINYSURF_MESSAGES_LANGUAGES de en fr it nl zh_CN)

find_package(PkgConfig REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)
find_package(ZLIB REQUIRED)
find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(JPEG REQUIRED)
find_package(PNG REQUIRED)
find_package(EXPAT REQUIRED)
if(WIN32)
  find_package(Iconv REQUIRED)
  find_library(REGEX_LIBRARY NAMES regex REQUIRED)
endif()
if(TINYSURF_BUILD_GTK OR TINYSURF_BUILD_HEADLESS)
  find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
  pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET gio-2.0)
endif()
if(TINYSURF_BUILD_GTK)
  pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk4 gthread-2.0 gmodule-export-2.0)
endif()
if(TINYSURF_BUILD_SDL)
  pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
  pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
endif()
if(TINYSURF_USE_QUICKJS)
  find_package(qjs CONFIG QUIET)
  if(NOT qjs_FOUND)
    if(NOT TINYSURF_FETCH_QUICKJS)
      message(FATAL_ERROR "QuickJS-ng not found: install it, set CMAKE_PREFIX_PATH, or enable TINYSURF_FETCH_QUICKJS")
    endif()
    message(STATUS "QuickJS-ng not found, building bundled commit ${TINYSURF_QUICKJS_COMMIT}")
    include(FetchContent)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(QJS_ENABLE_INSTALL OFF)
    set(QJS_BUILD_EXAMPLES OFF)
    set(QJS_BUILD_LIBC OFF)
    set(BUILD_SHARED_LIBS OFF)
    set(quickjs_exclude)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
      set(quickjs_exclude EXCLUDE_FROM_ALL)
    endif()
    FetchContent_Declare(quickjs
      URL https://github.com/quickjs-ng/quickjs/archive/${TINYSURF_QUICKJS_COMMIT}.tar.gz
      URL_HASH SHA256=${TINYSURF_QUICKJS_COMMIT_SHA256}
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      ${quickjs_exclude})
    FetchContent_MakeAvailable(quickjs)
    unset(BUILD_SHARED_LIBS)
  endif()
endif()
if(TINYSURF_USE_WEBP)
  pkg_check_modules(WEBP REQUIRED IMPORTED_TARGET libwebp)
endif()
if(TINYSURF_USE_JPEGXL)
  pkg_check_modules(JPEGXL REQUIRED IMPORTED_TARGET libjxl)
endif()
if(TINYSURF_USE_HARU_PDF)
  find_library(HPDF_LIBRARY hpdf REQUIRED)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_definitions(STMTEXPR=1)
endif()

if(TINYSURF_USE_SANITIZERS)
  set(sanitizer_flags -fsanitize=address -fsanitize=undefined)
  if(NOT TINYSURF_RECOVER_SANITIZERS)
    list(APPEND sanitizer_flags -fno-sanitize-recover)
  endif()
  add_compile_options(${sanitizer_flags})
  add_link_options(${sanitizer_flags})
endif()

set(TINYSURF_WARNING_FLAGS
  -W -Wall -Wundef -Wpointer-arith -Wcast-align -Wwrite-strings
  -Wmissing-declarations -Wuninitialized -Wno-unused-parameter
  -Wredundant-decls -Wstrict-prototypes -Wmissing-prototypes -Wnested-externs)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
  list(APPEND TINYSURF_WARNING_FLAGS -Wimplicit-fallthrough=5)
endif()

set(tinysurf_config_header)
foreach(setting TINYSURF_UA_FORMAT_STRING TINYSURF_HOMEPAGE
    TINYSURF_BUILTIN_LOG_FILTER TINYSURF_BUILTIN_VERBOSE_FILTER)
  string(REPLACE "\\" "\\\\" value "${${setting}}")
  string(REPLACE "\"" "\\\"" value "${value}")
  string(APPEND tinysurf_config_header "#define ${setting} \"${value}\"\n")
endforeach()
set(TINYSURF_CONFIG_HEADER ${CMAKE_BINARY_DIR}/tinysurf_config.h)
file(WRITE ${TINYSURF_CONFIG_HEADER}.tmp "${tinysurf_config_header}")
file(COPY_FILE ${TINYSURF_CONFIG_HEADER}.tmp ${TINYSURF_CONFIG_HEADER} ONLY_IF_DIFFERENT)
file(REMOVE ${TINYSURF_CONFIG_HEADER}.tmp)

set(TINYSURF_CORE_DEFINES
  WITH_JPEG
  LIBICONV_PLUG
  WITH_CURL
  WITH_OPENSSL
  WITH_UTF8PROC
  WITH_PNG
  WITH_BMP
  WITH_GIF
  WITH_NS_SVG
  WITH_NSSPRITE
  WITH_NSPSL
  WITH_NSLOG
  $<$<BOOL:${TINYSURF_USE_WEBP}>:WITH_WEBP>
  $<$<BOOL:${TINYSURF_USE_JPEGXL}>:WITH_JPEGXL>
  $<$<BOOL:${TINYSURF_USE_HARU_PDF}>:WITH_PDF_EXPORT>
  TINYSURF_LOG_LEVEL=${TINYSURF_LOG_LEVEL})

set(TINYSURF_CORE_LIBRARIES
  libcss
  libdom
  libhubbub
  libparserutils
  libwapcaplet
  libnsutils
  libnsbmp
  libnsgif
  libsvgtiny
  librosprite
  libnspsl
  libnslog
  libutf8proc
  CURL::libcurl
  OpenSSL::SSL
  OpenSSL::Crypto
  JPEG::JPEG
  PNG::PNG
  ZLIB::ZLIB
  $<$<BOOL:${TINYSURF_USE_WEBP}>:PkgConfig::WEBP>
  $<$<BOOL:${TINYSURF_USE_JPEGXL}>:PkgConfig::JPEGXL>
  $<$<BOOL:${TINYSURF_USE_HARU_PDF}>:${HPDF_LIBRARY}>
  $<$<PLATFORM_ID:Windows>:ws2_32>
  $<$<PLATFORM_ID:Windows>:${REGEX_LIBRARY}>
  m)

add_subdirectory(src)

if(BUILD_TESTING)
  enable_testing()
  if(TINYSURF_BUILD_GTK)
  add_executable(test_gtk_preferences_labels
    test/gtk_preferences_labels.c src/frontends/gtk/compat.c)
  target_include_directories(test_gtk_preferences_labels PRIVATE
    ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/src/include
    ${PROJECT_SOURCE_DIR}/src/frontends)
  target_link_libraries(test_gtk_preferences_labels PRIVATE PkgConfig::GTK)
  add_test(NAME gtk_preferences_labels COMMAND test_gtk_preferences_labels
    ${PROJECT_SOURCE_DIR}/src/frontends/gtk/res/gtk4/options.ui)
  set_tests_properties(gtk_preferences_labels PROPERTIES SKIP_RETURN_CODE 77)
  endif()
  pkg_check_modules(CHECK IMPORTED_TARGET check)
  if(CHECK_FOUND)
    add_subdirectory(test)
  else()
    message(STATUS "check not found, unit tests disabled")
  endif()
  if(TINYSURF_BUILD_HEADLESS)
    find_program(TINYSURF_OPENSSL_EXECUTABLE openssl)
    if(TINYSURF_OPENSSL_EXECUTABLE)
      add_test(NAME secure_dns
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/test/secure_dns.py
          $<TARGET_FILE:tinysurf-headless> ${TINYSURF_OPENSSL_EXECUTABLE})
      add_test(NAME gemini
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/test/gemini.py
          $<TARGET_FILE:tinysurf-headless> ${TINYSURF_OPENSSL_EXECUTABLE})
    endif()
    file(GLOB browser_tests CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/test/browser/*.html)
    foreach(page ${browser_tests})
      get_filename_component(name ${page} NAME_WE)
      add_test(NAME browser_${name}
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/test/browser/run.py
          --headless $<TARGET_FILE:tinysurf-headless> ${page})
    endforeach()
  endif()
endif()

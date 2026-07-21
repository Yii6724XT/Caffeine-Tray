cmake_minimum_required(VERSION 3.17)

# ─────────────────────────────────────────────────────────────────
# Generator & configuration setup
# ─────────────────────────────────────────────────────────────────
# Use a multi-config generator so Debug / Release can be selected at build time
# (cmake --build . --config Release) without reconfiguring.
# Recommended: cmake -G "Ninja Multi-Config" ..
set(CMAKE_CONFIGURATION_TYPES "Debug;Release" CACHE STRING "Available build configurations")

# For single-config generators (plain Ninja, Unix Makefiles) default to Release.
if(NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

# ─────────────────────────────────────────────────────────────────
# Compiler selection
# ─────────────────────────────────────────────────────────────────
# Prefer musl-gcc for a truly static, portable binary. It avoids the
# glibc NSS warnings that appear when statically linking libdbus with
# glibc (getaddrinfo/getpwnam_r/etc. still need shared NSS modules).
find_program(MUSL_GCC musl-gcc)
if(MUSL_GCC)
    set(CMAKE_C_COMPILER "${MUSL_GCC}" CACHE FILEPATH "C compiler" FORCE)
    message(STATUS "Using musl-gcc: ${MUSL_GCC}")
else()
    message(WARNING
        "musl-gcc not found. Falling back to the system compiler.\n"
        "Static linking with glibc may produce NSS warnings;\n"
        "install musl-gcc (e.g. 'dnf install musl-gcc') for a clean build.")
endif()

project(caffeine C)

# ─────────────────────────────────────────────────────────────────
# Project-level layout
# ─────────────────────────────────────────────────────────────────
# 3rdparty/dbus/
#   lib/libdbus-1.a         — static libdbus-1 library (musl-built)
#   include/dbus-1.0/dbus/  — public headers (dbus.h, dbus-*.h, dbus-arch-deps.h)
#
# All paths are relative to the source tree.

set(DBUS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/dbus")
set(DBUS_STATIC_LIB "${DBUS_ROOT}/lib/libdbus-1.a")
set(DBUS_INCLUDE_DIR "${DBUS_ROOT}/include/dbus-1.0")

# ─────────────────────────────────────────────────────────────────
# Compiler & linker setup
# ─────────────────────────────────────────────────────────────────
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
add_compile_definitions(_POSIX_C_SOURCE=199309L)

# ─────────────────────────────────────────────────────────────────
# Import the static library
# ─────────────────────────────────────────────────────────────────
if(NOT EXISTS "${DBUS_STATIC_LIB}")
    message(FATAL_ERROR
        "Static libdbus-1 not found at ${DBUS_STATIC_LIB}\n"
        "Rebuild it (musl-gcc recommended) with:\n"
        "  mkdir -p 3rdparty/dbus-src && cd 3rdparty/dbus-src\n"
        "  curl -L https://gitlab.freedesktop.org/dbus/dbus/-/archive/dbus-1.16.2/dbus-dbus-1.16.2.tar.gz -o dbus.tar.gz\n"
        "  tar xzf dbus.tar.gz && cd dbus-dbus-1.16.2\n"
        "  CC=musl-gcc meson setup build-musl -Ddefault_library=static -Dmessage_bus=false\n"
        "      -Dtools=false -Ddoxygen_docs=disabled -Dxml_docs=disabled\n"
        "      -Dmodular_tests=disabled -Dasserts=false -Dverbose_mode=false\n"
        "      -Dintrusive_tests=false -Dinstalled_tests=false\n"
        "      -Dx11_autolaunch=disabled -Dlaunchd=disabled -Dapparmor=disabled\n"
        "      -Dselinux=disabled -Dlibaudit=disabled -Dsystemd=disabled\n"
        "      --buildtype=release\n"
        "  ninja -C build-musl\n"
        "  mkdir -p ../../dbus/lib ../../dbus/include/dbus-1.0/dbus\n"
        "  cp build-musl/dbus/libdbus-1.a ../../dbus/lib/\n"
        "  cp dbus/dbus.h dbus/dbus-*.h ../../dbus/include/dbus-1.0/dbus/\n"
        "  cp build-musl/dbus/dbus-arch-deps.h ../../dbus/include/dbus-1.0/dbus/")
endif()

add_library(dbus-1 STATIC IMPORTED GLOBAL)
set_target_properties(dbus-1 PROPERTIES
    IMPORTED_LOCATION "${DBUS_STATIC_LIB}")

if(MUSL_GCC)
    # musl integrates pthread, rt and dl into libc; no extra libs needed.
    set_target_properties(dbus-1 PROPERTIES
        INTERFACE_LINK_LIBRARIES "")
else()
    # glibc static link needs explicit helper libraries.
    set_target_properties(dbus-1 PROPERTIES
        INTERFACE_LINK_LIBRARIES "pthread;rt;dl")
endif()

# ─────────────────────────────────────────────────────────────────
# Executable
# ─────────────────────────────────────────────────────────────────
add_executable(caffeine
    src/caffeine.c
    src/theme.c
    src/icon.c
    src/screensaver.c
    src/sni.c
)

target_include_directories(caffeine PRIVATE
    "${DBUS_INCLUDE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/icon"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if(MUSL_GCC)
    target_link_libraries(caffeine PRIVATE dbus-1)
else()
    target_link_libraries(caffeine PRIVATE dbus-1 pthread rt dl)
endif()

# Static link in both Debug and Release; the binary is intended to be
# self-contained. Debug keeps symbols; Release strips them below.
target_link_options(caffeine PRIVATE -static)

# Per-config compile flags
#   Debug:   -g -O0 (keep symbols, disable optimization)
#   Release: -O2 (optimize)
target_compile_options(caffeine PRIVATE
    $<$<CONFIG:Debug>:-g -O0>
    $<$<CONFIG:Release>:-O2>
)

# ─────────────────────────────────────────────────────────────────
# Post-build: strip the binary in Release only
# ─────────────────────────────────────────────────────────────────
# Use a small generated CMake script so the strip step is a no-op in Debug
# and actually strips in Release.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/strip-if-release.cmake" "
if(\"\${CONFIG}\" STREQUAL \"Release\")
    execute_process(COMMAND ${CMAKE_STRIP} --strip-all \${TARGET_FILE})
else()
    message(STATUS \"Skipping strip in \${CONFIG} config\")
endif()
")

add_custom_command(TARGET caffeine POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        -DCONFIG=$<CONFIG>
        -DTARGET_FILE=$<TARGET_FILE:caffeine>
        -P "${CMAKE_CURRENT_BINARY_DIR}/strip-if-release.cmake"
    COMMENT "Stripping caffeine in Release …"
    VERBATIM)

# ─────────────────────────────────────────────────────────────────
# Convenience targets
# ─────────────────────────────────────────────────────────────────
add_custom_target(dist
    COMMAND ${CMAKE_COMMAND} -E echo "=== caffeine build info: $<CONFIG> ==="
    COMMAND ls -lh "$<TARGET_FILE:caffeine>"
    COMMAND ${CMAKE_COMMAND} -E echo "================================"
    COMMENT "Show distribution build info"
    DEPENDS caffeine)
cmake_minimum_required(VERSION 3.16)
project(caffeine C)

# ─────────────────────────────────────────────────────────────────
# Project-level layout
# ─────────────────────────────────────────────────────────────────
# 3rdparty/dbus/
#   lib/libdbus-1.a         — static libdbus-1 library
#   include/dbus-1.0/dbus/  — public headers (dbus.h, dbus-*.h, dbus-arch-deps.h)
#
# All paths are relative to the source tree — no external dependencies
# beyond libc, libpthread, librt, libdl (all statically linked).

set(DBUS_ROOT  "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/dbus")
set(DBUS_STATIC_LIB  "${DBUS_ROOT}/lib/libdbus-1.a")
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
        "Rebuild it with:\n"
        "  cd /tmp && curl -L https://gitlab.freedesktop.org/dbus/dbus/-/archive/dbus-1.16.2/dbus-dbus-1.16.2.tar.gz -o dbus.tar.gz\n"
        "  tar xzf dbus.tar.gz && cd dbus-dbus-1.16.2\n"
        "  meson setup build-static -Ddefault_library=static -Dmessage_bus=false\n"
        "      -Dtools=false -Ddoxygen_docs=disabled -Dxml_docs=disabled\n"
        "      -Dmodular_tests=disabled -Dasserts=false -Dverbose_mode=false\n"
        "      -Dintrusive_tests=false -Dinstalled_tests=false\n"
        "      -Dx11_autolaunch=disabled -Dlaunchd=disabled -Dapparmor=disabled\n"
        "      -Dselinux=disabled -Dlibaudit=disabled -Dsystemd=disabled\n"
        "      --buildtype=release\n"
        "  ninja -C build-static\n"
        "  cp build-static/dbus/libdbus-1.a ${DBUS_STATIC_LIB}\n"
        "  cp dbus/dbus.h dbus/dbus-*.h ${DBUS_INCLUDE_DIR}/dbus/\n")
endif()

add_library(dbus-1 STATIC IMPORTED GLOBAL)
set_target_properties(dbus-1 PROPERTIES
    IMPORTED_LOCATION "${DBUS_STATIC_LIB}"
    INTERFACE_LINK_LIBRARIES "pthread;rt;dl")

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
target_link_libraries(caffeine PRIVATE dbus-1 pthread rt dl)
target_link_options(caffeine PRIVATE -static)

# ─────────────────────────────────────────────────────────────────
# Post-build: strip the binary
# ─────────────────────────────────────────────────────────────────
add_custom_command(TARGET caffeine POST_BUILD
    COMMAND strip --strip-all "$<TARGET_FILE:caffeine>"
    COMMENT "Stripping caffeine …"
    VERBATIM)

# ─────────────────────────────────────────────────────────────────
# Convenience target
# ─────────────────────────────────────────────────────────────────
add_custom_target(dist
    COMMAND ${CMAKE_COMMAND} -E echo "=== caffeine build info ==="
    COMMAND ls -lh "$<TARGET_FILE:caffeine>"
    COMMAND ${CMAKE_COMMAND} -E echo "==========================="
    COMMENT "Show distribution build info"
    DEPENDS caffeine)

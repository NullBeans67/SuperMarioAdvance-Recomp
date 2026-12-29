# libsodium 1.0.22 (ISC) and its author's CPace (BSD-2-Clause), unmodified:
#   https://download.libsodium.org/libsodium/releases/libsodium-1.0.22.tar.gz
#     sha256 adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349
#     (src/libsodium, LICENSE, AUTHORS; version.h is the tarball's builds/msvc one)
#   https://github.com/jedisct1/cpace, archive of master
#     sha256 b64eb33aae8584ce5bf94c3754c32be5071ecf6a5eeb1673cde7eef40fd696b5
# Kept in the tree so a clean build needs no download, no configure script and
# no installed package. Portable C only: without the HAVE_*INTRIN_H switches the
# SIMD files compile to nothing, and a match sends a few small packets a frame.
file(GLOB_RECURSE _rnet_sodium_c CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/libsodium/src/libsodium/*.c")
add_library(rnet_sodium STATIC ${_rnet_sodium_c} cpace/crypto_cpace.c)
set(_rnet_sodium_inc "${CMAKE_CURRENT_SOURCE_DIR}/libsodium/src/libsodium/include")
target_include_directories(rnet_sodium SYSTEM
  PUBLIC "${_rnet_sodium_inc}" "${CMAKE_CURRENT_SOURCE_DIR}/cpace")
target_include_directories(rnet_sodium PRIVATE "${_rnet_sodium_inc}/sodium")
target_compile_definitions(rnet_sodium PUBLIC SODIUM_STATIC=1 PRIVATE CONFIGURED=1)
set_target_properties(rnet_sodium PROPERTIES
  C_STANDARD 11 C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  target_compile_options(rnet_sodium PRIVATE /w)
  target_compile_definitions(rnet_sodium PRIVATE inline=__inline)
else()
  # What the library's own configure script asks for.
  target_compile_options(rnet_sodium PRIVATE -w -fno-strict-aliasing -fno-strict-overflow -fvisibility=hidden)
endif()
if(UNIX)
  find_package(Threads REQUIRED)
  target_compile_definitions(rnet_sodium PRIVATE HAVE_PTHREAD=1 _GNU_SOURCE=1)
  target_link_libraries(rnet_sodium PUBLIC Threads::Threads)
endif()

# rcheevos, RetroAchievements' client library (issue #167,
# docs/RETROACHIEVEMENTS.md): the v12.5.0 release, vendored unchanged in
# third_party/rcheevos (MIT, THIRD_PARTY.md). Plain C with no dependencies,
# so it builds wherever the program does: MinGW and MSVC, Linux, macOS,
# Android's NDK and iOS. It brings no networking; the program makes the
# requests itself (platform/http_get.h).
#
# Only what a ROM-based client needs is compiled: no disc, ZIP or encrypted
# hashing (the 32X is hashed as one buffer), no RAIntegration (the toolkit
# for making achievements), no libretro helpers, no Lua.
set(_rc ${CMAKE_SOURCE_DIR}/third_party/rcheevos)
add_library(rcheevos STATIC
    ${_rc}/src/rc_client.c
    ${_rc}/src/rc_compat.c
    ${_rc}/src/rc_util.c
    ${_rc}/src/rc_version.c
    ${_rc}/src/rapi/rc_api_common.c
    ${_rc}/src/rapi/rc_api_info.c
    ${_rc}/src/rapi/rc_api_runtime.c
    ${_rc}/src/rapi/rc_api_user.c
    ${_rc}/src/rcheevos/alloc.c
    ${_rc}/src/rcheevos/condition.c
    ${_rc}/src/rcheevos/condset.c
    ${_rc}/src/rcheevos/consoleinfo.c
    ${_rc}/src/rcheevos/format.c
    ${_rc}/src/rcheevos/lboard.c
    ${_rc}/src/rcheevos/memref.c
    ${_rc}/src/rcheevos/operand.c
    ${_rc}/src/rcheevos/rc_validate.c
    ${_rc}/src/rcheevos/richpresence.c
    ${_rc}/src/rcheevos/runtime.c
    ${_rc}/src/rcheevos/runtime_progress.c
    ${_rc}/src/rcheevos/trigger.c
    ${_rc}/src/rcheevos/value.c
    ${_rc}/src/rhash/hash.c
    ${_rc}/src/rhash/hash_rom.c
    ${_rc}/src/rhash/md5.c
)
target_include_directories(rcheevos PUBLIC ${_rc}/include)
target_compile_definitions(rcheevos PUBLIC
    RC_STATIC RC_DISABLE_LUA RC_CLIENT_SUPPORTS_HASH
    RC_HASH_NO_DISC RC_HASH_NO_ZIP RC_HASH_NO_ENCRYPTED)
# Its own code, built as its authors build it: their warnings are theirs.
if(MSVC)
    target_compile_options(rcheevos PRIVATE /W0 /utf-8)
    target_compile_definitions(rcheevos PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(rcheevos PRIVATE -w)
endif()
# rc_compat.c guards rc_client's state with a mutex (pthreads off Windows).
find_package(Threads REQUIRED)
target_link_libraries(rcheevos PUBLIC Threads::Threads)
set_target_properties(rcheevos PROPERTIES POSITION_INDEPENDENT_CODE ON)

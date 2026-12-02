# MuseScore import/export: a Qt-free static library, `mscz`.
#
# In the app (added after the `verovio` target), pugixml and miniz come from
# Verovio's library. Built on its own (cmake -S backend/mscz -B build-mscz),
# it compiles them itself and also builds the mscz-convert tool and the tests.
cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(mscz LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    set(MSCZ_STANDALONE ON)
else()
    set(MSCZ_STANDALONE OFF)
endif()

set(MSCZ_VEROVIO ${CMAKE_CURRENT_LIST_DIR}/../../third_party/verovio)

add_library(mscz STATIC
    api.cpp common.cpp mei_read.cpp mei_write.cpp mscx_read.cpp mscx_read114.cpp mscx_write.cpp musicxml_write.cpp zip.cpp)
target_include_directories(mscz PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_compile_features(mscz PUBLIC cxx_std_20)
set_target_properties(mscz PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(TARGET verovio)
    target_link_libraries(mscz PUBLIC verovio)
else()
    add_library(mscz_deps STATIC deps.cpp)
    target_include_directories(mscz_deps PUBLIC
        ${MSCZ_VEROVIO}/include/pugi ${MSCZ_VEROVIO}/include/zip ${MSCZ_VEROVIO}/src/pugi)
    target_compile_options(mscz_deps PRIVATE -w)
    set_target_properties(mscz_deps PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(mscz PUBLIC mscz_deps)
endif()

option(MSCZ_BUILD_TOOLS "Build mscz-convert and the mscz tests" ${MSCZ_STANDALONE})
if(MSCZ_BUILD_TOOLS)
    set(MSCZ_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
    add_executable(mscz-convert ${MSCZ_ROOT}/tools/mscz-convert.cpp)
    target_link_libraries(mscz-convert PRIVATE mscz)

    enable_testing()
    add_executable(mscz-tests ${MSCZ_ROOT}/tests/mscz/tests.cpp)
    target_link_libraries(mscz-tests PRIVATE mscz)
    add_test(NAME mscz-tests COMMAND mscz-tests ${MSCZ_ROOT})
endif()

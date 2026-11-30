# Benchmark of Verovio on the tablet. Verovio is built here as a static
# library, so it shares the statically linked libstdc++ of the executable.
cmake_minimum_required(VERSION 3.15)
project(verovio-bench CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(VEROVIO ${CMAKE_SOURCE_DIR}/../third_party/verovio)
file(GLOB VEROVIO_SOURCES
    ${VEROVIO}/src/*.cpp ${VEROVIO}/libmei/dist/*.cpp ${VEROVIO}/libmei/addons/*.cpp
    ${VEROVIO}/src/midi/*.cpp ${VEROVIO}/src/crc/*.cpp ${VEROVIO}/src/pugi/*.cpp
    ${VEROVIO}/src/json/jsonxx.cc)
add_library(verovio STATIC ${VEROVIO_SOURCES})
target_include_directories(verovio PUBLIC
    ${VEROVIO}/include ${VEROVIO}/include/vrv ${VEROVIO}/include/crc ${VEROVIO}/include/midi
    ${VEROVIO}/include/json ${VEROVIO}/include/pugi ${VEROVIO}/include/tuning-library
    ${VEROVIO}/include/zip ${VEROVIO}/libmei/dist ${VEROVIO}/libmei/addons)
target_compile_definitions(verovio PUBLIC
    NO_HUMDRUM_SUPPORT NO_DARMS_SUPPORT NO_PAE_SUPPORT NO_GABC_SUPPORT NO_RUNTIME
    RESOURCE_DIR="/home/root/verovio-bench/data")
target_compile_options(verovio PRIVATE -w)

add_executable(bench bench.cpp)
target_link_libraries(bench PRIVATE verovio)

cmake_minimum_required(VERSION 3.16)
project(rescoreable LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# On the tablet, the backend uses the tablet's own Qt: compiled against Qt 6
# headers of the PC (any 6.x up to the tablet's 6.10), linked against the
# libraries copied by scripts/fetch-sysroot.sh. libstdc++ is linked
# dynamically like Qt's; the tablet's (GCC 15) is newer than the cross
# compiler's.
option(RM_TABLET "Build for the tablet, against its Qt" OFF)
if(RM_TABLET)
    set(RM_SYSROOT ${CMAKE_SOURCE_DIR}/build-rm/sysroot CACHE PATH "The tablet's Qt libraries (scripts/fetch-sysroot.sh)")
    set(SYSROOT ${RM_SYSROOT})
    if(NOT EXISTS ${SYSROOT}/libQt6Gui.so.6)
        message(FATAL_ERROR "No tablet Qt libraries in ${SYSROOT}: run scripts/fetch-sysroot.sh")
    endif()
    # Qt's headers: QT_HEADERS holds QtCore, QtGui... (the dev shell sets it;
    # elsewhere, like /usr/include/x86_64-linux-gnu/qt6 on Debian)
    set(QT_HEADERS "$ENV{QT_HEADERS}" CACHE PATH "Qt 6 headers")
    set(QT_SVG_HEADERS "$ENV{QT_SVG_HEADERS}" CACHE PATH "Qt SVG headers, if not with the others")
    if(NOT QT_SVG_HEADERS)
        set(QT_SVG_HEADERS ${QT_HEADERS})
    endif()
    if(NOT EXISTS ${QT_HEADERS}/QtCore/QString OR NOT EXISTS ${QT_SVG_HEADERS}/QtSvg/QSvgRenderer)
        message(FATAL_ERROR "No Qt 6 headers in QT_HEADERS (${QT_HEADERS}) or QT_SVG_HEADERS (${QT_SVG_HEADERS})")
    endif()
    string(REPLACE "-static-libstdc++" "" CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
    add_link_options(-Wl,--allow-shlib-undefined)
    foreach(module Core Gui Svg Network)
        add_library(Qt6::${module} SHARED IMPORTED)
        set_target_properties(Qt6::${module} PROPERTIES IMPORTED_LOCATION ${SYSROOT}/libQt6${module}.so.6)
    endforeach()
    set_target_properties(Qt6::Core PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${QT_HEADERS};${QT_HEADERS}/QtCore")
    set_target_properties(Qt6::Gui PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${QT_HEADERS}/QtGui" INTERFACE_LINK_LIBRARIES Qt6::Core)
    set_target_properties(Qt6::Network PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${QT_HEADERS}/QtNetwork" INTERFACE_LINK_LIBRARIES Qt6::Core)
    set_target_properties(Qt6::Svg PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${QT_SVG_HEADERS};${QT_SVG_HEADERS}/QtSvg" INTERFACE_LINK_LIBRARIES Qt6::Gui)
else()
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Svg Network)
endif()

# Verovio, as a static library
set(VEROVIO ${CMAKE_SOURCE_DIR}/third_party/verovio)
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
    RESOURCE_DIR="verovio")
target_compile_options(verovio PRIVATE -w)
if(NOT RM_TABLET)
    enable_testing()
    # mscz-convert and the converter's tests, on a PC
    set(MSCZ_BUILD_TOOLS ON)
endif()
add_subdirectory(backend/mscz) # MuseScore import/export, the `mscz` library

# The backend, started by AppLoad as backend/entry
add_executable(entry backend/main.cpp backend/engraver.cpp backend/ink.cpp backend/score.cpp backend/share.cpp
    backend/ireal.cpp backend/handwriting/chordreader.cpp backend/handwriting/glyphnet.cpp)
target_include_directories(entry PRIVATE backend)
target_link_libraries(entry PRIVATE verovio mscz Qt6::Gui Qt6::Svg Qt6::Network)

# The frontend, packed into resources.rcc
if(NOT RCC_EXECUTABLE AND DEFINED ENV{RCC_EXECUTABLE})
    set(RCC_EXECUTABLE $ENV{RCC_EXECUTABLE})
endif()
find_program(RCC_EXECUTABLE NAMES rcc REQUIRED)
file(GLOB_RECURSE QML_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/ui/*)
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/resources.rcc
    COMMAND ${RCC_EXECUTABLE} --binary -o ${CMAKE_BINARY_DIR}/resources.rcc ${CMAKE_SOURCE_DIR}/application.qrc
    DEPENDS ${CMAKE_SOURCE_DIR}/application.qrc ${QML_FILES}
)
add_custom_target(resources ALL DEPENDS ${CMAKE_BINARY_DIR}/resources.rcc)

# The AppLoad application directory: cmake --install <build> --prefix dist/rescoreable.
# Verovio's fonts and glyphs go in backend/verovio, next to the backend.
install(TARGETS entry DESTINATION backend)
install(FILES manifest.json icon.png LICENSE ${CMAKE_BINARY_DIR}/resources.rcc DESTINATION .)
install(DIRECTORY ${VEROVIO}/data/ DESTINATION backend/verovio)
install(DIRECTORY samples DESTINATION backend)
# The handwritten glyphs' network, trained by tools/train_glyphs.py
install(FILES data/glyphs.dat data/digits.dat DESTINATION backend OPTIONAL)

# Tests, on the PC
if(NOT RM_TABLET)
    enable_testing()
    add_executable(score_test tests/score_test.cpp backend/score.cpp)
    target_include_directories(score_test PRIVATE backend)
    target_link_libraries(score_test PRIVATE verovio)
    target_compile_definitions(score_test PRIVATE VEROVIO_DATA="${VEROVIO}/data")
    add_test(NAME score COMMAND score_test)
    # iReal Pro charts; ireal_test <file> prints the charts in a file
    add_executable(ireal_test tests/ireal_test.cpp backend/ireal.cpp backend/score.cpp)
    target_include_directories(ireal_test PRIVATE backend)
    target_link_libraries(ireal_test PRIVATE verovio Qt6::Core)
    target_compile_definitions(ireal_test PRIVATE VEROVIO_DATA="${VEROVIO}/data")
    add_test(NAME ireal COMMAND ireal_test)
    add_executable(excerpt_test tests/excerpt_test.cpp backend/engraver.cpp backend/score.cpp)
    target_include_directories(excerpt_test PRIVATE backend)
    target_link_libraries(excerpt_test PRIVATE verovio Qt6::Gui Qt6::Svg)
    foreach(score "samples/Ode to Joy.mei" tests/scores/melody-64.mei tests/scores/piano-100.mei)
        get_filename_component(name ${score} NAME_WE)
        string(REPLACE " " "-" name ${name})
        add_test(NAME excerpts-${name} COMMAND excerpt_test ${VEROVIO}/data "${CMAKE_SOURCE_DIR}/${score}")
    endforeach()
    # Prepares the glyphs tools/train_glyphs.py trains data/glyphs.dat on
    add_executable(prepare_glyphs tools/prepare_glyphs.cpp backend/handwriting/chordreader.cpp)
    target_include_directories(prepare_glyphs PRIVATE backend)
    add_executable(read_chords tools/read_chords.cpp backend/handwriting/chordreader.cpp backend/handwriting/glyphnet.cpp)
    target_include_directories(read_chords PRIVATE backend)
    add_executable(chordreader_test tests/chordreader_test.cpp backend/handwriting/chordreader.cpp)
    target_include_directories(chordreader_test PRIVATE backend)
    add_test(NAME chordreader COMMAND chordreader_test)
    add_executable(render tools/render.cpp backend/engraver.cpp)
    target_include_directories(render PRIVATE backend)
    target_link_libraries(render PRIVATE verovio Qt6::Gui Qt6::Svg)
endif()

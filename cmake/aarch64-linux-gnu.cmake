# CMake toolchain for the reMarkable Paper Pro family (aarch64) without Nix,
# with a distribution's cross compiler, like Debian's and Ubuntu's
# g++-aarch64-linux-gnu:
#   cmake -B build-rm/app -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux-gnu.cmake -DRM_TABLET=ON ...
# Another compiler prefix: -DRM_CROSS_PREFIX=aarch64-none-linux-gnu-

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(RM_CROSS_PREFIX "aarch64-linux-gnu-" CACHE STRING "Prefix of the cross compiler's commands")
set(CMAKE_C_COMPILER ${RM_CROSS_PREFIX}gcc)
set(CMAKE_CXX_COMPILER ${RM_CROSS_PREFIX}g++)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

cmake_minimum_required(VERSION 3.21)
project(iris VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(NOT TARGET mango::mango)
    find_package(mango REQUIRED)
endif()

add_library(iris STATIC
    source/canvas.cpp
    source/widgets.cpp
)
add_library(iris::iris ALIAS iris)

target_compile_features(iris PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(iris PRIVATE /utf-8)
endif()
target_include_directories(iris PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(iris PUBLIC mango::mango)

set(ui_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/iris")
configure_package_config_file(
    irisConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/irisConfig.cmake"
    INSTALL_DESTINATION "${ui_package_dir}"
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/irisConfigVersion.cmake"
    COMPATIBILITY SameMinorVersion
)
install(TARGETS iris EXPORT irisTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT iris)
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" COMPONENT iris)
install(EXPORT irisTargets NAMESPACE iris::
    DESTINATION "${ui_package_dir}" COMPONENT iris)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/irisConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/irisConfigVersion.cmake"
    DESTINATION "${ui_package_dir}" COMPONENT iris)

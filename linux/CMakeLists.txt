cmake_minimum_required(VERSION 3.31)

project(PGLibLinux LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

get_filename_component(PG_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(PG_LIB_DIR "${PG_REPO_ROOT}/PGLib")

add_compile_definitions(PG_FULL_VERSION="linux" PG_PRERELEASE=0 UNICODE _UNICODE PAL_STDCPP_COMPAT)

# nifly is a static library linked into the shared PGLib
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory("${PG_REPO_ROOT}/external/nifly" nifly)

find_package(spdlog REQUIRED CONFIG)
find_package(bsa REQUIRED CONFIG)
find_package(Boost REQUIRED)
find_package(directxtex REQUIRED CONFIG)
find_package(miniz REQUIRED CONFIG)
find_package(nlohmann_json REQUIRED CONFIG)
find_package(nlohmann_json_schema_validator REQUIRED)
find_package(cpptrace REQUIRED CONFIG)
find_package(OpenMP REQUIRED)

file(GLOB_RECURSE PGLIB_SOURCES CONFIGURE_DEPENDS "${PG_LIB_DIR}/src/*.cpp")
file(GLOB_RECURSE PGLIB_HEADERS CONFIGURE_DEPENDS "${PG_LIB_DIR}/include/*.hpp")
list(FILTER PGLIB_SOURCES EXCLUDE REGEX "/src/platform/PlatformWindows\\.cpp$")

add_library(PGLib SHARED ${PGLIB_SOURCES} ${PGLIB_HEADERS})
target_include_directories(PGLib PUBLIC "${PG_LIB_DIR}/include" "${PG_REPO_ROOT}/PGMutagen/include")
target_link_libraries(PGLib PUBLIC
    spdlog::spdlog
    bsa::bsa
    Boost::headers
    nifly
    miniz::miniz
    Microsoft::DirectXTex
    nlohmann_json::nlohmann_json
    nlohmann_json_schema_validator::validator
    cpptrace::cpptrace
    OpenMP::OpenMP_CXX
)

add_executable(texbench bench/texbench.cpp)
target_compile_definitions(texbench PRIVATE PAL_STDCPP_COMPAT)
target_link_libraries(texbench PRIVATE Microsoft::DirectXTex OpenMP::OpenMP_CXX)

find_package(GTest CONFIG REQUIRED)
set(PG_TESTS_DIR "${PG_REPO_ROOT}/PGTests")
add_executable(pgtextests
    "${PG_TESTS_DIR}/src/main.cpp"
    "${PG_TESTS_DIR}/src/TestUtil.cpp"
    "${PG_TESTS_DIR}/src/DDSBuilder.cpp"
    "${PG_TESTS_DIR}/src/BSABuilder.cpp"
    "${PG_TESTS_DIR}/src/FakeGame.cpp"
    "${PG_TESTS_DIR}/src/PGTexturesTest.cpp"
    "${PG_TESTS_DIR}/src/patchers/PatcherTextureTest.cpp"
    test/PGMutagenStub.cpp
)
target_include_directories(pgtextests PRIVATE "${PG_TESTS_DIR}/include")
target_link_libraries(pgtextests PRIVATE PGLib GTest::gtest GTest::gmock)

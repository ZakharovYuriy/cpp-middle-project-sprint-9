cmake_minimum_required(VERSION 3.30)
project(MandelbrotFractal  VERSION 1.0.0 LANGUAGES CXX)

cmake_policy(SET CMP0169 OLD)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # Не больше одной ошибки за раз
    add_compile_options(-fmax-errors=1)
endif()

# Ищем необходимые библиотеки
find_package(GTest REQUIRED)
find_package(SFML COMPONENTS graphics window system REQUIRED)

include(FetchContent)
FetchContent_Declare(
  CPM
  GIT_REPOSITORY https://github.com/cpm-cmake/CPM.cmake
  GIT_TAG origin/master
)
FetchContent_MakeAvailable(CPM)

CPMAddPackage(
    NAME stdexec
    GITHUB_REPOSITORY NVIDIA/stdexec
    GIT_TAG main # This will always pull the latest code from the `main` branch. You may also use a specific release version or tag
    OPTIONS
        "STDEXEC_BUILD_EXAMPLES OFF"
        "STDEXEC_BUILD_TESTS OFF"
)

file(GLOB HEADER_FILES "${CMAKE_SOURCE_DIR}/include/*.hpp")
file(GLOB SRC_FILES "${CMAKE_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM SRC_FILES "${CMAKE_SOURCE_DIR}/src/main.cpp")

# Создаём библиотеку без main (INTERFACE, если нет .cpp файлов)
if(SRC_FILES)
    add_library(${PROJECT_NAME}_imp STATIC ${SRC_FILES} ${HEADER_FILES})
    set(_imp_visibility PUBLIC)
else()
    add_library(${PROJECT_NAME}_imp INTERFACE)
    set(_imp_visibility INTERFACE)
endif()

# Добавляем в проект используемые сторонние PRIVATE
target_include_directories(${PROJECT_NAME}_imp ${_imp_visibility}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${stdexec_SOURCE_DIR}/include
    ${SFML_INCLUDE_DIR}
)
message(STATUS "matplotplusplus_SOURCE_DIR = ${matplotplusplus_SOURCE_DIR}")
target_link_libraries(${PROJECT_NAME}_imp ${_imp_visibility}
    STDEXEC::stdexec
    sfml-graphics sfml-window sfml-system)

# Создаём исполняемый таргет и линкуем к нему статическую библиотеку
add_executable(${PROJECT_NAME} "${CMAKE_SOURCE_DIR}/src/main.cpp")
target_link_libraries(${PROJECT_NAME} PUBLIC ${PROJECT_NAME}_imp)

#
# Тесты
#
# Рекурсивно ищем все используемые в тестах .cpp файлы
file(GLOB TEST_SRC_FILES "${CMAKE_SOURCE_DIR}/tests/*.cpp")

add_executable(unit_tests "${TEST_SRC_FILES}")
target_link_libraries(unit_tests PRIVATE
    ${PROJECT_NAME}_imp
    GTest::GTest
    GTest::Main
    STDEXEC::stdexec
    sfml-graphics sfml-window sfml-system)

target_include_directories(unit_tests PUBLIC 
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${stdexec_SOURCE_DIR}/include
    ${matplotplusplus_SOURCE_DIR}/source)

# Включаем тестирование
enable_testing()
add_test(NAME unit_tests COMMAND unit_tests)

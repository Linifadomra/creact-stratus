cmake_minimum_required(VERSION 3.24)

project(creact_stratus
        VERSION 0.1.0
        DESCRIPTION "Stratus render backend for creact"
        LANGUAGES C CXX
)

if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CREACT_STRATUS_STANDALONE TRUE)
else ()
    set(CREACT_STRATUS_STANDALONE FALSE)
endif ()

option(CREACT_STRATUS_BUILD_TESTS "Build the creact-stratus render tests" ${CREACT_STRATUS_STANDALONE})
set(CREACT_STRATUS_CREACT_SOURCE "" CACHE PATH
        "creact checkout to build when no creact::creact target exists yet")
set(CREACT_STRATUS_STRATUS_SOURCE "" CACHE PATH
        "Stratus checkout to build when no stratus::stratus target exists yet")

if (NOT TARGET stratus::stratus AND CREACT_STRATUS_STRATUS_SOURCE)
    add_subdirectory("${CREACT_STRATUS_STRATUS_SOURCE}" stratus)
endif ()
if (NOT TARGET creact::creact AND CREACT_STRATUS_CREACT_SOURCE)
    add_subdirectory("${CREACT_STRATUS_CREACT_SOURCE}" creact)
endif ()

if (NOT TARGET creact::creact)
    message(FATAL_ERROR
            "creact-stratus: no creact::creact target. Add creact first, or point "
            "-DCREACT_STRATUS_CREACT_SOURCE at a creact checkout.")
endif ()
if (NOT TARGET stratus::stratus)
    message(FATAL_ERROR
            "creact-stratus: no stratus::stratus target. Add Stratus first, or point "
            "-DCREACT_STRATUS_STRATUS_SOURCE at a Stratus checkout.")
endif ()

get_target_property(_creact_stratus_creact_dir creact SOURCE_DIR)

include(cmake/shaders.cmake)

add_library(creact_stratus STATIC
        src/frame_recorder.cpp
        src/frame_recorder_layers.cpp
        src/frame_recorder_shadows.cpp
        src/glyph_atlas.cpp
        src/pipelines.cpp
        src/register.cpp
        src/render_targets.cpp
        src/renderer.cpp
        src/texture_cache.cpp
)
add_library(creact::stratus ALIAS creact_stratus)
target_include_directories(creact_stratus
        PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${_creact_stratus_creact_dir}/src
)
target_link_libraries(creact_stratus PUBLIC creact::creact stratus::stratus)
target_compile_features(creact_stratus PUBLIC cxx_std_20)
if (NOT MSVC)
    target_compile_options(creact_stratus PRIVATE -Wall -Wextra -Wno-unused-parameter
            -Wno-missing-field-initializers -Wno-missing-designated-field-initializers)
endif ()

creact_stratus_generate_shaders(creact_stratus
        SOURCE_DIR ${_creact_stratus_creact_dir}/shaders
        OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated
)

if (CREACT_STRATUS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif ()

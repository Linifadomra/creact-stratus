set(CREACT_STRATUS_SHADER_NAMES
        box.vert box.frag
        text.vert text.frag
        image.vert image.frag
        effect.vert effect.frag
        blur.vert blur.frag
        blit.vert blit.frag)

function(creact_stratus_generate_shaders target)
    cmake_parse_arguments(ARG "" "SOURCE_DIR;OUTPUT_DIR" "" ${ARGN})
    set(output "${ARG_OUTPUT_DIR}/creact_stratus_shaders.h")
    set(script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/generate_shaders.cmake")
    set(inputs)
    foreach (name IN LISTS CREACT_STRATUS_SHADER_NAMES)
        list(APPEND inputs "${ARG_SOURCE_DIR}/${name}.hlsl")
    endforeach ()

    add_custom_command(
            OUTPUT "${output}"
            COMMAND ${CMAKE_COMMAND}
                    "-DSOURCE_DIR=${ARG_SOURCE_DIR}"
                    "-DOUTPUT=${output}"
                    "-DNAMES=${CREACT_STRATUS_SHADER_NAMES}"
                    -P "${script}"
            DEPENDS ${inputs} "${script}"
            COMMENT "creact-stratus: generating shaders from creact's HLSL"
            VERBATIM)
    add_custom_target(${target}_shaders DEPENDS "${output}")
    add_dependencies(${target} ${target}_shaders)
    target_include_directories(${target} PRIVATE "${ARG_OUTPUT_DIR}")
endfunction()

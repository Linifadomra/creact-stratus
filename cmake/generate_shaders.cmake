set(uniform_slots Globals=0 Clip=1 Gradient=2 Effect=3 BlurParams=3 BlitRect=4)

set(header "#pragma once\n\n#include <string_view>\n\nnamespace creact::stratus_shaders {\n")
foreach (name IN LISTS NAMES)
    file(READ "${SOURCE_DIR}/${name}.hlsl" code)

    foreach (entry IN LISTS uniform_slots)
        string(REPLACE "=" ";" pair "${entry}")
        list(GET pair 0 block)
        list(GET pair 1 slot)
        string(REGEX REPLACE
                "cbuffer ${block} : register\\(b[0-9]+, space[0-9]+\\)"
                "[[vk::binding(${slot}, 3)]] cbuffer ${block}"
                code "${code}")
    endforeach ()

    string(REGEX REPLACE
            "(Texture2D(<[a-z0-9]+>)?) ([A-Za-z0-9_]+) : register\\(t([0-9]+), space2\\)"
            "[[vk::binding(\\4, 0)]] \\1 \\3"
            code "${code}")
    string(REGEX REPLACE
            "SamplerState ([A-Za-z0-9_]+) : register\\(s([0-9]+), space2\\)"
            "[[vk::binding(\\2, 1)]] SamplerState \\1"
            code "${code}")

    string(FIND "${code}" "register(" leftover)
    if (NOT leftover EQUAL -1)
        message(FATAL_ERROR "creact-stratus: ${name}.hlsl has a register() binding that was not translated")
    endif ()

    set(translated "${OUTPUT}.${name}")
    file(WRITE "${translated}" "${code}")
    file(READ "${translated}" hex HEX)
    file(REMOVE "${translated}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "'\\\\x\\1'," bytes "${hex}")
    string(MAKE_C_IDENTIFIER "${name}" symbol)
    string(APPEND header "    inline constexpr char ${symbol}_bytes[] = {${bytes}};\n")
    string(APPEND header
            "    inline constexpr std::string_view ${symbol}{${symbol}_bytes, sizeof(${symbol}_bytes)};\n")
endforeach ()
string(APPEND header "}\n")
file(WRITE "${OUTPUT}" "${header}")

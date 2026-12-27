# How the factory data (styles, songs, note maps, Casal's tables) goes into the generated headers.
# Clang on macOS takes a raw string literal of any size; MSVC stops at 65 535 bytes, so everywhere else the bytes of each file go
# into an array. -DVALONGO_EMBED_AS_BYTES=ON/OFF forces either form (ON to test the array form on a Mac).
if(APPLE)
    set(_valongo_embed_default OFF)
else()
    set(_valongo_embed_default ON)
endif()
option(VALONGO_EMBED_AS_BYTES "Embed factory data as byte arrays instead of raw string literals" ${_valongo_embed_default})

# valongo_embed_text(<file> <delimiter> <symbol> <definition var> <expression var>)
# Sets <expression var> to a C++ expression of type const char* with the file's text, and <definition var> to what must be written
# before the table that uses it: the array called <symbol> in the array form, nothing otherwise.
function(valongo_embed_text file delimiter symbol definition_var expression_var)
    set(${definition_var} "" PARENT_SCOPE)
    if(VALONGO_EMBED_AS_BYTES)
        # In pieces: one regular expression over a whole large file is slow in CMake.
        file(READ "${file}" hex HEX)
        string(LENGTH "${hex}" length)
        set(bytes "")
        set(at 0)
        while(at LESS length)
            string(SUBSTRING "${hex}" ${at} 2048 piece)
            string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," piece "${piece}")
            string(APPEND bytes "${piece}")
            math(EXPR at "${at} + 2048")
        endwhile()
        set(${definition_var} "inline const unsigned char ${symbol}[] = { ${bytes}0 };\n" PARENT_SCOPE)
        set(${expression_var} "reinterpret_cast<const char*> (${symbol})" PARENT_SCOPE)
    else()
        file(READ "${file}" text)
        string(FIND "${text}" ")${delimiter}\"" clash)
        if(NOT clash EQUAL -1)
            message(FATAL_ERROR "${file} contains the raw-string delimiter )${delimiter}\"")
        endif()
        set(${expression_var} "R\"${delimiter}(${text})${delimiter}\"" PARENT_SCOPE)
    endif()
endfunction()

# The project-wide warning set, and clang-tidy when asked for, on one of the app's own targets.
# Usage: radiobird_set_warnings(<target>)
function(radiobird_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /w14640 /w14265 /w14062 /utf-8)
        if(RADIOBIRD_WERROR)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Wshadow
            -Wconversion
            -Wsign-conversion
            -Wnon-virtual-dtor
            -Wold-style-cast
            -Woverloaded-virtual
            -Wnull-dereference
            -Wdouble-promotion
            -Wformat=2
        )
        if(RADIOBIRD_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()

    if(RADIOBIRD_ENABLE_CLANG_TIDY)
        find_program(RADIOBIRD_CLANG_TIDY_EXE NAMES clang-tidy)
        if(NOT RADIOBIRD_CLANG_TIDY_EXE)
            message(FATAL_ERROR "RADIOBIRD_ENABLE_CLANG_TIDY is on but clang-tidy was not found")
        endif()
        set_target_properties(${target} PROPERTIES
            CXX_CLANG_TIDY "${RADIOBIRD_CLANG_TIDY_EXE};--quiet")
    endif()
endfunction()

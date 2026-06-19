# cxxmgen(<MODULE-NAME>
#     OUTPUT <PATH>
#     HEADERS <PATH>...
#     [IL_HEADER <PATH>]
#     [REPLACE_PATHS <FROM>:<TO>...]
#     [RESTRICT]
#     [RESTRICT_PATHS <PATH>...]
#     [NAMESPACE <NESTED-NAME-SPECIFIER>]
#     [ANGLE_BRACKETS]
#     [JOBS <JOBS>]
#     [CLANG_OPTS <OPT>...]
# )
function(cxxmgen module_name)
    cmake_parse_arguments(ARG
        "RESTRICT;ANGLE_BRACKETS"
        "OUTPUT;IL_HEADER;NAMESPACE;JOBS"
        "HEADERS;REPLACE_PATHS;RESTRICT_PATHS;CLANG_OPTS"
        ${ARGN}
    )

    if(NOT DEFINED ARG_OUTPUT)
        message(FATAL_ERROR "cxxmgen requires an OUTPUT argument")
    endif()

    if(NOT DEFINED ARG_HEADERS)
        message(FATAL_ERROR "cxxmgen requires at least one header in HEADERS")
    endif()

    if(NOT CXXMGEN_EXECUTABLE)
        if(TARGET cxxmgen::cxxmgen)
            set(CXXMGEN_EXECUTABLE cxxmgen::cxxmgen)
        else()
            message(FATAL_ERROR
                "cxxmgen could not find the cxxmgen executable. "
                "Call find_package(cxxmgen CONFIG REQUIRED) or set CXXMGEN_EXECUTABLE."
            )
        endif()
    endif()

    set(cmd ${CXXMGEN_EXECUTABLE} ${module_name} ${ARG_HEADERS} -o ${ARG_OUTPUT})

    if(DEFINED ARG_IL_HEADER)
        list(APPEND cmd --internal-linkage-as-header ${ARG_IL_HEADER})
    endif()

    foreach(pair ${ARG_REPLACE_PATHS})
        string(REPLACE ":" ";" pair_list "${pair}")
        list(GET pair_list 0 from)
        list(GET pair_list 1 to)
        list(APPEND cmd --replace-path ${from} "$<1:${to}>")
    endforeach()

    if(DEFINED ARG_NAMESPACE)
        list(APPEND cmd --namespace ${ARG_NAMESPACE})
    endif()

    if(DEFINED ARG_ANGLE_BRACKETS)
        list(APPEND cmd --angle-brackets)
    endif()

    if(ARG_RESTRICT)
        list(APPEND cmd --restrict)
    endif()

    if(DEFINED ARG_RESTRICT_PATHS)
        foreach(path IN LISTS ARG_RESTRICT_PATHS)
            list(APPEND cmd --restrict=${path})
        endforeach()
    endif()

    if(DEFINED ARG_JOBS)
        list(APPEND cmd -j ${ARG_JOBS})
    else()
        list(APPEND cmd -j 1)
    endif()

    list(APPEND cmd --)

    if(DEFINED ARG_CLANG_OPTS)
        list(APPEND cmd ${ARG_CLANG_OPTS})
    endif()

    list(JOIN cmd " " cmd_str)
    message(VERBOSE "${cmd_str}")

    add_custom_command(
        OUTPUT ${ARG_OUTPUT}
        COMMAND ${cmd}
        DEPENDS ${ARG_HEADERS}
        VERBATIM
    )
endfunction()

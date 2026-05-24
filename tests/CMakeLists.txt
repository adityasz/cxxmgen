find_program(LIT_TOOL NAMES lit REQUIRED)

set(CMG_BINARY_DIR "${CMAKE_BINARY_DIR}/tools")

configure_file(lit.cfg.py.in lit.cfg.py @ONLY)

add_custom_target(test-cxxmgen
    COMMAND ${LIT_TOOL} ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS cxxmgen
    USES_TERMINAL
    COMMENT "Running tests"
)

find_program(LIT_TOOL NAMES lit REQUIRED)

set(CMG_BINARY_DIR "${CMAKE_BINARY_DIR}/src")

configure_file(lit.cfg.py.in lit.cfg.py @ONLY)

add_custom_target(test-cmg
    COMMAND ${LIT_TOOL} ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS cmg
    USES_TERMINAL
    COMMENT "Running tests"
)

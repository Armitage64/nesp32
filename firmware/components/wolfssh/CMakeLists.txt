# wolfSSH (third_party/wolfssh), its client only, for NESterm (nesp_ssh).
# S3 builds only, as wolfssl is.
if(NOT IDF_TARGET STREQUAL "esp32s3")
    idf_component_register()
    return()
endif()
set(root "${CMAKE_CURRENT_LIST_DIR}/../../../third_party/wolfssh")
idf_component_register(SRCS "${root}/src/internal.c" "${root}/src/io.c" "${root}/src/log.c"
                            "${root}/src/ossh.c" "${root}/src/port.c" "${root}/src/ssh.c"
                       INCLUDE_DIRS "${root}"
                       REQUIRES wolfssl lwip)
# WOLFSSH_TERM: a terminal asked for (pty-req) and its size changed;
# HAVE_SYS_IOCTL_H and the port header: its type from TERM. NO_TERMIOS: no
# local terminal's modes to copy (and ESP-IDF 6 has no termios.h).
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    WOLFSSH_LWIP NO_FILESYSTEM NO_WOLFSSH_SERVER WOLFSSH_TERM WOLFSSH_KEYBOARD_INTERACTIVE
    NO_TERMIOS)
target_compile_definitions(${COMPONENT_LIB} PRIVATE HAVE_SYS_IOCTL_H)
target_compile_options(${COMPONENT_LIB} PRIVATE -w
    "SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/nesp_wolfssh_port.h")

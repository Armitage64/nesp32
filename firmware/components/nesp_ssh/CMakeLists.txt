# NESterm's SSH client (nesp_ssh.c), on wolfSSH. S3 builds only, as
# NESterm is (wolfssl's CMakeLists.txt).
if(NOT IDF_TARGET STREQUAL "esp32s3")
    idf_component_register()
    return()
endif()
idf_component_register(SRCS "nesp_ssh.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES wolfssh wolfssl)

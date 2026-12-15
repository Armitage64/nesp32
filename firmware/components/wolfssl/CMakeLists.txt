# wolfCrypt (third_party/wolfssl), as NESterm's SSH needs it: the settings
# are include/user_settings.h. Only the S3's builds have NESterm (a StickC
# Plus2 has no keyboard), so only they build it.
if(NOT IDF_TARGET STREQUAL "esp32s3")
    idf_component_register()
    return()
endif()
set(root "${CMAKE_CURRENT_LIST_DIR}/../../../third_party/wolfssl")
set(names aes asn coding curve25519 dh ecc ed25519 error fe_low_mem fe_operations ge_low_mem
          ge_operations hash hmac kdf logging md5 memory random rsa sha sha256 sha512 signature
          sp_int wc_encrypt wc_port wolfmath)
set(srcs)
foreach(name ${names})
    list(APPEND srcs "${root}/wolfcrypt/src/${name}.c")
endforeach()
# wolfSSL's settings.h includes "FreeRTOS.h" as it is, for whatever
# includes them: the directory it is in is public.
idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS "include" "${root}"
                                    "${IDF_PATH}/components/freertos/FreeRTOS-Kernel/include/freertos"
                       REQUIRES esp_hw_support esp_timer freertos heap)
target_compile_definitions(${COMPONENT_LIB} PUBLIC WOLFSSL_USER_SETTINGS)
# Their code, not ours: its warnings are not ours to fix. And on Xtensa
# wolfSSL warns, always, that it takes its small curve25519 and ed25519.
target_compile_options(${COMPONENT_LIB} PRIVATE -w)
target_compile_options(${COMPONENT_LIB} INTERFACE -Wno-cpp)

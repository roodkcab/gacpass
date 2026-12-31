# Source lists and generated files from the matching VC-WIN64A configuration.
# Do not infer the file list by globbing: some sources are included by other C files.
foreach(name IN ITEMS crypto ssl)
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/${name}.txt" sources)
    add_library(openssl_${name} STATIC)
    foreach(src IN LISTS sources)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${src}")
            target_sources(openssl_${name} PRIVATE "${src}")
        else()
            target_sources(openssl_${name} PRIVATE "${openssl_SOURCE_DIR}/${src}")
        endif()
    endforeach()
    target_include_directories(openssl_${name} SYSTEM PUBLIC include "${openssl_SOURCE_DIR}/include")
    target_include_directories(openssl_${name} PRIVATE
        . crypto providers/common/include providers/common/include/prov
        "${openssl_SOURCE_DIR}" "${openssl_SOURCE_DIR}/crypto" "${openssl_SOURCE_DIR}/crypto/modes"
        "${openssl_SOURCE_DIR}/providers/common/include" "${openssl_SOURCE_DIR}/providers/fips/include"
        "${openssl_SOURCE_DIR}/providers/implementations/include")
    target_compile_definitions(openssl_${name} PRIVATE
        OPENSSL_BUILDING_OPENSSL OPENSSL_SYS_WIN32 L_ENDIAN OPENSSL_PIC
        _CRT_SECURE_NO_DEPRECATE _WINSOCK_DEPRECATED_NO_WARNINGS
        OPENSSLDIR="" ENGINESDIR="" MODULESDIR="")
    target_compile_options(openssl_${name} PRIVATE /w)
endforeach()
target_compile_definitions(openssl_crypto PRIVATE STATIC_LEGACY)
target_link_libraries(openssl_crypto PUBLIC ws2_32 crypt32 advapi32 user32)
target_link_libraries(openssl_ssl PUBLIC openssl_crypto)

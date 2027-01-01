set(GACPASS_SIGN_IDENTITY "-" CACHE STRING "macOS code signing identity (- for ad-hoc)")
set(sandbox ${CMAKE_CURRENT_SOURCE_DIR}/Safari/Sandbox.entitlements)
set(safari_dir ${CMAKE_CURRENT_SOURCE_DIR}/Safari)
set(chrome_dir ${CMAKE_CURRENT_SOURCE_DIR}/Chrome)

add_library(WindowLauncher STATIC Bridge/Summon.mm)
target_compile_options(WindowLauncher PRIVATE -fobjc-arc -fapplication-extension)
target_link_libraries(WindowLauncher PUBLIC "-framework AppKit")
target_link_libraries(gacpass-bridge PRIVATE WindowLauncher)

add_library(SafariNative STATIC Safari/Native.mm)
target_compile_options(SafariNative PRIVATE -fobjc-arc -fapplication-extension)
target_link_libraries(SafariNative PUBLIC GacPassTransport WindowLauncher)

add_executable(GacPassSafari Safari/Handler.mm)
target_compile_options(GacPassSafari PRIVATE -fobjc-arc -fapplication-extension)
target_link_options(GacPassSafari PRIVATE -fapplication-extension -Wl,-e,_NSExtensionMain)
target_link_libraries(GacPassSafari PRIVATE SafariNative "-framework SafariServices")

# Reuse Chrome's action, shortcut and permissions. Safari runs a nonpersistent event page.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${chrome_dir}/manifest.json)
file(READ ${chrome_dir}/manifest.json manifest)
string(REGEX REPLACE "\n[ \t]*//[^\n]*" "" manifest "${manifest}")
foreach(key key minimum_chrome_version)
    string(JSON manifest REMOVE "${manifest}" ${key})
endforeach()
string(JSON manifest SET "${manifest}" version "\"${PROJECT_VERSION}\"")
string(JSON manifest SET "${manifest}" background
    [[{"scripts":["native.js","background.js"],"persistent":false}]])
file(CONFIGURE OUTPUT Safari/manifest.json CONTENT "${manifest}" @ONLY)
configure_file(Safari/Info.plist.in Safari/Info.plist)

file(GLOB locale_files CONFIGURE_DEPENDS ${chrome_dir}/_locales/*/messages.json)
file(GLOB browser_icons ${chrome_dir}/*.png)
set(resources ${browser_icons} ${chrome_dir}/main.html ${chrome_dir}/main.js ${chrome_dir}/background.js
    ${safari_dir}/native.js ${CMAKE_CURRENT_BINARY_DIR}/Safari/manifest.json)
set(extension "$<TARGET_BUNDLE_DIR:GacPass>/Contents/PlugIns/GacPassSafari.appex")
set(info ${CMAKE_CURRENT_BINARY_DIR}/Safari/Info.plist)
set(bridge "$<TARGET_FILE_DIR:GacPass>/gacpass-bridge")
add_dependencies(GacPass gacpass-bridge GacPassSafari)
set_property(TARGET GacPass APPEND PROPERTY LINK_DEPENDS
    $<TARGET_FILE:gacpass-bridge> $<TARGET_FILE:GacPassSafari> ${sandbox} ${info} ${resources} ${locale_files})
add_custom_command(TARGET GacPass POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${extension}/Contents/MacOS" "${extension}/Contents/Resources"
    COMMAND ${CMAKE_COMMAND} -E copy ${info} "${extension}/Contents/"
    COMMAND ${CMAKE_COMMAND} -E copy ${resources} "${extension}/Contents/Resources/"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:GacPassSafari> "${extension}/Contents/MacOS/"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:gacpass-bridge> "${bridge}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${chrome_dir}/_locales" "${extension}/Contents/Resources/_locales"
    COMMAND codesign --force --sign "${GACPASS_SIGN_IDENTITY}" --entitlements ${sandbox} "${extension}"
    COMMAND codesign --force --sign "${GACPASS_SIGN_IDENTITY}" "${bridge}"
    COMMAND codesign --force --sign "${GACPASS_SIGN_IDENTITY}" $<TARGET_BUNDLE_DIR:GacPass>
    VERBATIM)

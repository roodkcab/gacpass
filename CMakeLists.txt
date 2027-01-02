cmake_minimum_required(VERSION 3.25)
project(GacPass VERSION 2.3.0 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 23)
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET 13.3 CACHE STRING "" FORCE)
    endif()
elseif(WIN32)
    if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Use MSVC x64")
    endif()
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
    add_compile_options(/utf-8 /bigobj)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
elseif(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "wGac 不能用 gcc 编译，请用较新的 clang（CC=clang CXX=clang++）")
endif()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
include(ExternalProject)

# ---------------------------------------------------------------- GacUI
set(GACUI_DIR ${CMAKE_SOURCE_DIR}/ThirdParty/GacUI)
add_library(GacUI STATIC
    ${GACUI_DIR}/Vlpp.cpp
    ${GACUI_DIR}/VlppOS.cpp
    ${GACUI_DIR}/VlppRegex.cpp
    ${GACUI_DIR}/VlppReflection.cpp
    ${GACUI_DIR}/VlppGlrParser.cpp
    ${GACUI_DIR}/VlppWorkflowLibrary.cpp
    ${GACUI_DIR}/GacUI.cpp
)
target_include_directories(GacUI SYSTEM PUBLIC ${GACUI_DIR})
target_compile_definitions(GacUI PUBLIC VCZH_DEBUG_NO_REFLECTION)
target_compile_options(GacUI PRIVATE -w)

if(WIN32)
    target_sources(GacUI PRIVATE ${GACUI_DIR}/Vlpp.Windows.cpp ${GACUI_DIR}/VlppOS.Windows.cpp)
else()
    target_sources(GacUI PRIVATE ${GACUI_DIR}/Vlpp.Linux.cpp ${GACUI_DIR}/VlppOS.Linux.cpp)
endif()

if(APPLE)
    # VlppOS.Linux.cpp 在 macOS 上用到 std::malloc 却没有包含 <cstdlib>
    set_source_files_properties(${GACUI_DIR}/VlppOS.Linux.cpp PROPERTIES COMPILE_OPTIONS "-include;cstdlib")
    target_link_libraries(GacUI PUBLIC "-framework Network" "-framework CoreFoundation")

    set(IGAC_DIR ${CMAKE_SOURCE_DIR}/ThirdParty/iGac/Mac)
    file(GLOB IGAC_SERVICES ${IGAC_DIR}/NativeWindow/OSX/ServicesImpl/*.mm)
    file(GLOB IGAC_WINDOWS ${IGAC_DIR}/NativeWindow/OSX/*.mm)
    add_library(GacPlatform STATIC
        ${IGAC_DIR}/GraphicsElement/CoreGraphics/GuiCocoaElement.cpp
        ${IGAC_DIR}/GraphicsElement/CoreGraphics/GuiGraphicsCoreGraphics.mm
        ${IGAC_DIR}/GraphicsElement/CoreGraphics/GuiGraphicsCoreGraphicsRenderers.mm
        ${IGAC_DIR}/GraphicsElement/CoreGraphics/GuiGraphicsLayoutProviderCoreText.mm
        ${IGAC_DIR}/NativeWindow/CocoaAutomationService.cpp
        ${IGAC_DIR}/NativeWindow/OSX/CoreGraphics/CoreGraphicsApp.mm
        ${IGAC_WINDOWS}
        ${IGAC_SERVICES}
    )
    set_source_files_properties(${IGAC_DIR}/NativeWindow/CocoaAutomationService.cpp PROPERTIES COMPILE_OPTIONS "-x;objective-c++")
    target_include_directories(GacPlatform SYSTEM PUBLIC ${IGAC_DIR})
    target_link_libraries(GacPlatform PUBLIC GacUI
        "-framework ImageIO" "-framework Cocoa" "-framework Quartz" "-framework CoreGraphics"
        "-framework UniformTypeIdentifiers" "-framework Carbon")
elseif(WIN32)
    add_library(GacPlatform STATIC ${GACUI_DIR}/GacUI.Windows.cpp)
    # The Windows UI Automation provider uses the SDK min/max macros.
    target_compile_options(GacPlatform PRIVATE /UNOMINMAX)
    target_link_libraries(GacPlatform PUBLIC GacUI dwmapi imm32 comctl32)
else()
    find_package(PkgConfig REQUIRED)
    find_package(Threads REQUIRED)
    find_package(X11 REQUIRED COMPONENTS Xfixes)
    pkg_check_modules(WGAC REQUIRED IMPORTED_TARGET
        wayland-client wayland-cursor xkbcommon cairo pangocairo fontconfig gio-2.0 libdecor-0)
    option(GACPASS_PORTABLE "Link OpenSSL and liburing statically for Linux packages" OFF)
    if(GACPASS_PORTABLE)
        find_library(URING_ARCHIVE NAMES liburing.a REQUIRED)
        target_link_libraries(GacUI PUBLIC ${URING_ARCHIVE})
    else()
        pkg_check_modules(URING REQUIRED IMPORTED_TARGET liburing)
        target_link_libraries(GacUI PUBLIC PkgConfig::URING)
    endif()
    target_link_libraries(GacUI PUBLIC Threads::Threads anl)

    set(WGAC_DIR ${CMAKE_SOURCE_DIR}/ThirdParty/wGac/WGac)
    file(GLOB_RECURSE WGAC_SOURCES ${WGAC_DIR}/*.cpp ${WGAC_DIR}/*.c)
    add_library(GacPlatform STATIC ${WGAC_SOURCES})
    # WGacController.cpp 用到 POSIX 函数却没有包含 <unistd.h>
    set_source_files_properties(${WGAC_DIR}/WGacController.cpp PROPERTIES COMPILE_OPTIONS "-include;unistd.h")
    target_include_directories(GacPlatform SYSTEM PUBLIC
        ${WGAC_DIR} ${WGAC_DIR}/Renderers ${WGAC_DIR}/Services ${WGAC_DIR}/Protocol)
    target_link_libraries(GacPlatform PUBLIC GacUI PkgConfig::WGAC X11::X11 X11::Xfixes ${CMAKE_DL_LIBS} rt)
endif()
if(TARGET GacPlatform)
    target_include_directories(GacPlatform PRIVATE Lib)
    target_compile_options(GacPlatform PRIVATE -w)
endif()

# ---------------------------------------------------------------- SQLite3MultipleCiphers
FetchContent_Declare(sqlite3mc
    URL https://github.com/utelle/SQLite3MultipleCiphers/releases/download/v2.8.0/sqlite3mc-2.8.0-sqlite-3.54.1-amalgamation.zip
    URL_HASH SHA256=426d5f6c1800f6da21bb2f6b8c1ec8f7cd219b48bc4d54319859e5c345444c0f
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
FetchContent_MakeAvailable(sqlite3mc)
add_library(sqlite3mc_static STATIC ${sqlite3mc_SOURCE_DIR}/sqlite3mc_amalgamation.c)
target_include_directories(sqlite3mc_static SYSTEM PUBLIC ${sqlite3mc_SOURCE_DIR})
target_compile_definitions(sqlite3mc_static PRIVATE
    SQLITE_TEMP_STORE=3                     # 临时表、排序只用内存
    SQLITE_DEFAULT_FILE_PERMISSIONS=0600
    SQLITE_ENABLE_DBPAGE_VTAB               # 解锁时逐页校验 HMAC
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE3MC_SECURE_MEMORY=1               # 释放内存前清零
)
target_compile_options(sqlite3mc_static PRIVATE -w)
if(NOT MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    target_compile_options(sqlite3mc_static PRIVATE -msse4.2 -maes)
endif()

# ---------------------------------------------------------------- OpenSSL（需要 >= 3.5）
if(APPLE OR WIN32 OR GACPASS_PORTABLE)
    set(openssl_download
        URL https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz
        URL_HASH SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
        DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
    if(WIN32)
        FetchContent_Declare(openssl ${openssl_download})
        FetchContent_MakeAvailable(openssl)
        add_subdirectory(ThirdParty/OpenSSL-Windows)
    else()
        # Stage install_dev under the build tree without embedding the runner's home in libcrypto.
        set(OPENSSL_PREFIX ${CMAKE_BINARY_DIR}/opt/gacpass/openssl)
        if(APPLE)
            set(openssl_target darwin64-${CMAKE_SYSTEM_PROCESSOR}-cc -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET})
        else()
            set(openssl_target linux-x86_64)
        endif()
        ExternalProject_Add(openssl_build
            ${openssl_download}
            CONFIGURE_COMMAND <SOURCE_DIR>/Configure ${openssl_target}
                no-shared no-tests no-docs no-apps no-module --prefix=/opt/gacpass/openssl --libdir=lib
            BUILD_COMMAND make -j8
            INSTALL_COMMAND make install_dev DESTDIR=${CMAKE_BINARY_DIR}
            BUILD_BYPRODUCTS ${OPENSSL_PREFIX}/lib/libssl.a ${OPENSSL_PREFIX}/lib/libcrypto.a
            LOG_CONFIGURE ON LOG_BUILD ON LOG_INSTALL ON LOG_OUTPUT_ON_FAILURE ON)
        file(MAKE_DIRECTORY ${OPENSSL_PREFIX}/include)
        foreach(name IN ITEMS crypto ssl)
            add_library(openssl_${name} STATIC IMPORTED)
            set_target_properties(openssl_${name} PROPERTIES
                IMPORTED_LOCATION ${OPENSSL_PREFIX}/lib/lib${name}.a
                INTERFACE_INCLUDE_DIRECTORIES ${OPENSSL_PREFIX}/include)
            add_dependencies(openssl_${name} openssl_build)
        endforeach()
    endif()
    add_library(OpenSSL::Crypto ALIAS openssl_crypto)
    add_library(OpenSSL::SSL ALIAS openssl_ssl)
else()
    find_package(OpenSSL 3.5 REQUIRED)
endif()

# 两端共用的原生客户端与传输层，不链接数据库或界面
add_library(GacPassTransport STATIC
    Lib/bridge/BrowserClient.cpp
    Lib/vault/Crypto.cpp
    Sync/Socket.cpp
    Sync/Channel.cpp
    Sync/PairExchange.cpp
)
target_include_directories(GacPassTransport PUBLIC ${CMAKE_SOURCE_DIR} Lib)
target_link_libraries(GacPassTransport PUBLIC OpenSSL::SSL OpenSSL::Crypto)

# ---------------------------------------------------------------- 保险库与工具，不依赖界面
add_library(GacPassCore STATIC
    Lib/bridge/BridgeServer.cpp
    Lib/bridge/HostMatch.cpp
    Lib/PasswordGenerator.cpp
    Lib/Totp.cpp
    Lib/TwoFactor.cpp
    Lib/Utf8.cpp
    Lib/vault/LegacyImport.cpp
    Lib/vault/Sqlite.cpp
    Lib/vault/Vault.cpp
    Lib/vault/VaultSync.cpp
    Lib/vault/VaultTags.cpp
    Sync/SyncEngine.cpp
    Sync/Wire.cpp
)
target_include_directories(GacPassCore PUBLIC ${CMAKE_SOURCE_DIR} Lib)
target_link_libraries(GacPassCore PUBLIC GacUI GacPassTransport PRIVATE sqlite3mc_static)

# ---------------------------------------------------------------- 界面
add_library(GacPassUI STATIC
    Lib/Strings.cpp
    View/Messages.cpp
    ViewModel/BrowserRequest.cpp
    ViewModel/ClipboardGuard.cpp
    ViewModel/Code.cpp
    ViewModel/CodeBookViewModel.cpp
    ViewModel/EditCodeViewModel.cpp
    ViewModel/EntryHistory.cpp
    ViewModel/LoginViewModel.cpp
    ViewModel/RegisterViewModel.cpp
    ViewModel/Session.cpp
    ViewModel/SettingsViewModel.cpp
    ViewModel/SyncViewModel.cpp
    ViewModel/TagViewModel.cpp
    ViewModel/ViewModel.cpp
)
target_include_directories(GacPassUI PUBLIC ${CMAKE_SOURCE_DIR})
target_link_libraries(GacPassUI PUBLIC GacPassCore)

if(WIN32)
    target_sources(GacPassTransport PRIVATE Lib/Platform.Windows.cpp)
    target_link_libraries(GacPassTransport PUBLIC iphlpapi)
    target_sources(GacPassCore INTERFACE ${CMAKE_SOURCE_DIR}/Lib/SecureDelete.cpp)
else()
    target_sources(GacPassTransport PRIVATE Lib/Platform.cpp)
endif()

set(VIEW_SOURCES
    View/Canvas.cpp
    View/DevicePage.cpp
    View/DevicePairing.cpp
    View/BrowserSetup.cpp
    View/Drag.cpp
    View/EditPage.cpp
    View/Qr.cpp
    ThirdParty/quirc/quirc.c
    ThirdParty/quirc/identify.c
    ThirdParty/quirc/decode.c
    ThirdParty/quirc/version_db.c
    View/EntryTags.cpp
    View/Glide.cpp
    View/Icons.cpp
    View/LockPage.cpp
    View/MainWindow.cpp
    View/Menu.cpp
    View/SettingsPage.cpp
    View/Sidebar.cpp
    View/Theme.cpp
    View/Silk.cpp
    View/TagInput.cpp
    View/TagUndo.cpp
    View/Toast.cpp
    View/Ui.cpp
    View/VaultPage.cpp
)
if(WIN32)
    set(CMAKE_C_STANDARD 17)
    add_library(GacPassViews STATIC ${VIEW_SOURCES} View/CanvasDirect2D.cpp View/Windows.cpp
        Bridge/Registration.Windows.cpp View/Summon.Windows.cpp)
    target_link_libraries(GacPassViews PUBLIC GacPassUI GacPlatform)
    file(GLOB translations CONFIGURE_DEPENDS RELATIVE "${CMAKE_SOURCE_DIR}/Chrome"
        "${CMAKE_SOURCE_DIR}/Chrome/_locales/*/messages.json")
    set(locale_id 214)
    set(locale_resources "")
    set(locale_files "")
    foreach(path IN LISTS translations)
        string(APPEND locale_resources "${locale_id} RCDATA \"../Chrome/${path}\"\n")
        string(APPEND locale_files "L\"${path}\",\n")
        math(EXPR locale_id "${locale_id} + 1")
    endforeach()
    file(CONFIGURE OUTPUT BrowserLocales.inc CONTENT "@locale_files@" @ONLY)
    target_include_directories(GacPassViews PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    configure_file(Packaging/Windows.rc.in Windows.rc @ONLY)
    add_executable(GacPass WIN32 Main.cpp Cli.cpp Bridge/Main.cpp ${CMAKE_CURRENT_BINARY_DIR}/Windows.rc)
    target_include_directories(GacPass PRIVATE Packaging)
    target_link_libraries(GacPass PRIVATE GacPassViews delayimp)
    # Restrict direct imports to System32. Defer D3D11 and MSVFW32 so their dependencies
    # (DXGI and WINMM) load after wWinMain calls SetDefaultDllDirectories.
    target_link_options(GacPass PRIVATE /DEPENDENTLOADFLAG:0x800
        /DELAYLOAD:d3d11.dll /DELAYLOAD:msvfw32.dll)
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT GacPass)
else()
    # SecureDelete 没有被直接引用，放在可执行文件里才不会被链接器丢掉
    add_executable(GacPass Main.cpp Cli.cpp Lib/SecureDelete.cpp ${VIEW_SOURCES})
    target_link_libraries(GacPass PRIVATE GacPassUI GacPlatform)
endif()
if(APPLE)
    set_source_files_properties(View/Qr.cpp PROPERTIES LANGUAGE OBJCXX)
    target_sources(GacPass PRIVATE View/CanvasQuartz.mm View/Summon.mm)
    set_source_files_properties(View/Summon.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
elseif(NOT WIN32)
    target_sources(GacPass PRIVATE View/CanvasCairo.cpp)
endif()

if(NOT WIN32)

# ---------------------------------------------------------------- 浏览器启动的桥接程序
add_executable(gacpass-bridge Bridge/Main.cpp)
target_link_libraries(gacpass-bridge PRIVATE GacPassTransport)

# ---------------------------------------------------------------- 打包
file(GLOB LICENSES ${CMAKE_SOURCE_DIR}/ThirdParty/licenses/*)
file(GLOB FONTS ${CMAKE_SOURCE_DIR}/Packaging/fonts/*.ttf)
if(APPLE)
    # 第三方库都是静态链接，GacPass.app 自成一体，拷到任意目录都能启动
    list(APPEND LICENSES ${CMAKE_SOURCE_DIR}/LICENSE.md)
    set(ICON ${CMAKE_SOURCE_DIR}/Packaging/GacPass.icns)
    target_sources(GacPass PRIVATE ${ICON} ${LICENSES} ${FONTS})
    set_source_files_properties(${ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_source_files_properties(${LICENSES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/licenses)
    set_source_files_properties(${FONTS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/fonts)
    set_target_properties(GacPass PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/Packaging/Info.plist.in)
    # 桥接程序和安装脚本放进 GacPass.app，桥接程序变动时也要重新打包签名
    set(BRIDGE_INSTALLER ${CMAKE_SOURCE_DIR}/Bridge/install-native-host.sh)
    target_sources(GacPass PRIVATE ${BRIDGE_INSTALLER})
    set_source_files_properties(${BRIDGE_INSTALLER} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    foreach(locale en zh-Hans ja fr de es ar)
        set(strings Packaging/${locale}.lproj/InfoPlist.strings)
        target_sources(GacPass PRIVATE ${strings})
        set_source_files_properties(${strings} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/${locale}.lproj)
    endforeach()
    include(Safari/Package.cmake)
    install(TARGETS GacPass BUNDLE DESTINATION .)
else()
    install(TARGETS GacPass gacpass-bridge RUNTIME DESTINATION bin)
    install(PROGRAMS Bridge/install-native-host.sh DESTINATION share/gacpass)
    foreach(size 16 24 32 48 64 128 256 512)
        install(FILES Packaging/icons/${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME gacpass.png)
    endforeach()
    install(FILES ${LICENSES} DESTINATION share/doc/gacpass)
    # 直接运行编译结果时也能找到字体
    file(COPY ${FONTS} DESTINATION ${CMAKE_BINARY_DIR}/fonts)
    install(FILES ${FONTS} DESTINATION share/gacpass/fonts)
    # .desktop 要写绝对路径，安装时才知道前缀
    install(CODE "configure_file(\"${CMAKE_SOURCE_DIR}/Packaging/GacPass.desktop.in\"
        \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/share/applications/GacPass.desktop\" @ONLY)")
endif()

endif()

# ---------------------------------------------------------------- 测试
enable_testing()
# 每个 TEST(名字) 注册成一条 ctest 用例
function(gacpass_add_tests target source)
    add_executable(${target} ${source})
    file(STRINGS ${source} lines REGEX "^TEST\\(")
    if(NOT APPLE)
        list(REMOVE_ITEM lines "TEST(Safari_pairing)")
    endif()
    if(NOT WIN32)
        list(REMOVE_ITEM lines "TEST(Lock_released_after_process_termination)")
    endif()
    foreach(line IN LISTS lines)
        string(REGEX REPLACE "^TEST\\((.*)\\).*" "\\1" name "${line}")
        add_test(NAME ${target}.${name} COMMAND ${target} ${name})
    endforeach()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${source})
endfunction()

gacpass_add_tests(VaultTests tests/VaultTests.cpp)
target_link_libraries(VaultTests PRIVATE GacPassCore)

gacpass_add_tests(ViewModelTests tests/ViewModelTests.cpp)
target_link_libraries(ViewModelTests PRIVATE GacPassUI)

gacpass_add_tests(LanguageTests tests/LanguageTests.cpp)
target_link_libraries(LanguageTests PRIVATE GacPassUI)
target_compile_definitions(LanguageTests PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME Extension.Locales COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/tests/Locales.cmake)
if(APPLE)
    add_test(NAME Packaging.Locales COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_BUNDLE_DIR:GacPass>
        -DROOT=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/tests/PackageLocales.cmake)
else()
    find_program(NODE_EXECUTABLE node)
    if(NODE_EXECUTABLE)
        add_test(NAME Extension.Popup COMMAND ${NODE_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/Popup.cjs)
    endif()
    if(NOT WIN32)
        add_test(NAME Packaging.Locales COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR}
            -P ${CMAKE_SOURCE_DIR}/tests/PackageLocales.cmake)
    endif()
endif()

gacpass_add_tests(SyncTests tests/SyncTests.cpp)
target_link_libraries(SyncTests PRIVATE GacPassUI)

# 命令行设备，供 tests/two_instances.py 和跨机联调使用
add_executable(SyncTool tests/SyncTool.cpp)
target_link_libraries(SyncTool PRIVATE GacPassUI)

# 直接编译 Glide.cpp，不带界面的其他代码
gacpass_add_tests(GlideTests tests/GlideTests.cpp)
target_sources(GlideTests PRIVATE View/Glide.cpp)
target_link_libraries(GlideTests PRIVATE GacPassCore)
target_compile_definitions(GlideTests PRIVATE REFERENCE_PATH="${CMAKE_SOURCE_DIR}/tests/scroll-reference.json")

# 直接编译 Drag.cpp，不带界面的其他代码
gacpass_add_tests(DragTests tests/DragTests.cpp)
target_sources(DragTests PRIVATE View/Drag.cpp)
target_link_libraries(DragTests PRIVATE GacPassCore)

if(WIN32)
    gacpass_add_tests(WindowsTests tests/WindowsTests.cpp)
    target_sources(WindowsTests PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/Windows.rc)
    target_include_directories(WindowsTests PRIVATE Packaging)
    target_compile_definitions(WindowsTests PRIVATE CHROME_DIR="${CMAKE_SOURCE_DIR}/Chrome")
    target_link_libraries(WindowsTests PRIVATE GacPassViews)
    return()
endif()

gacpass_add_tests(BridgeTests tests/BridgeTests.cpp)
target_link_libraries(BridgeTests PRIVATE GacPassUI)
add_dependencies(BridgeTests gacpass-bridge)
target_compile_definitions(BridgeTests PRIVATE
    BRIDGE_PATH="$<TARGET_FILE:gacpass-bridge>"
    INSTALLER_PATH="${CMAKE_SOURCE_DIR}/Bridge/install-native-host.sh")

if(APPLE)
    gacpass_add_tests(SummonTests tests/SummonTests.mm)
    target_sources(SummonTests PRIVATE View/Summon.mm)
    target_include_directories(SummonTests PRIVATE ${CMAKE_SOURCE_DIR} Lib)
    target_compile_options(SummonTests PRIVATE -fobjc-arc)
    target_compile_definitions(SummonTests PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_link_libraries(SummonTests PRIVATE GacPlatform "-framework JavaScriptCore")

    # Exercise the extension client in its own sandbox, without launching Safari.
    add_executable(SafariClient MACOSX_BUNDLE tests/SafariClient.mm)
    set_target_properties(SafariClient PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER com.github.roodkcab.gacpass.testclient)
    target_compile_options(SafariClient PRIVATE -fobjc-arc)
    target_link_libraries(SafariClient PRIVATE SafariNative "-framework JavaScriptCore")
    set(web_tests ${CMAKE_SOURCE_DIR}/tests/SafariWeb.js)
    set_property(TARGET SafariClient APPEND PROPERTY LINK_DEPENDS ${sandbox} ${resources} ${web_tests})
    add_custom_command(TARGET SafariClient POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:SafariClient>/Contents/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy ${resources} ${web_tests} "$<TARGET_BUNDLE_DIR:SafariClient>/Contents/Resources/"
        COMMAND codesign --force --sign - --entitlements ${sandbox} $<TARGET_BUNDLE_DIR:SafariClient>
        VERBATIM)
    add_dependencies(BridgeTests SafariClient)
    target_compile_definitions(BridgeTests PRIVATE SAFARI_CLIENT="$<TARGET_FILE:SafariClient>")
endif()

include(GNUInstallDirs)
find_package(Threads REQUIRED)
if(WIN32)
    enable_language(RC)
    add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
    elseif(MINGW)
        add_link_options(-static)
    endif()
    add_library(relay STATIC windows/Relay.cpp)
    option(L4D2_DIAGNOSTICS "Show live UDP relay counters in the Windows client" OFF)
    if(L4D2_DIAGNOSTICS)
        target_compile_definitions(relay PUBLIC L4D2_DIAGNOSTICS)
    endif()
    target_link_libraries(relay PUBLIC ws2_32 iphlpapi)
    set(relay_test_source ../tests/windows/relay_test.cpp)
else()
    add_library(relay STATIC Relay.cpp)
    set(relay_test_source ../tests/relay_test.cpp)
endif()
target_include_directories(relay PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(relay PUBLIC Threads::Threads)

add_executable(socatCmdGenerator socatCmdGenerator.cpp)
target_link_libraries(socatCmdGenerator PRIVATE relay)
install(TARGETS socatCmdGenerator RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
    if(WIN32)
        add_executable(ipv4_selection_test ../tests/ipv4_selection_test.cpp)
        target_link_libraries(ipv4_selection_test PRIVATE relay)
        add_test(NAME ipv4_selection_test COMMAND ipv4_selection_test)
    endif()

    add_executable(relay_test ${relay_test_source})
    target_link_libraries(relay_test PRIVATE relay)
    add_test(NAME relay_test COMMAND relay_test)
    set_tests_properties(relay_test PROPERTIES TIMEOUT 15)
endif()

if(WIN32)
    function(configure_win32_ui target)
        target_sources(${target} PRIVATE windows/app.rc)
        target_include_directories(${target} PRIVATE windows)
        target_link_libraries(${target} PRIVATE relay comctl32 user32 gdi32 advapi32)
        if(MSVC)
            # app.rc embeds the complete manifest at resource ID 1.
            target_link_options(${target} PRIVATE /MANIFEST:NO)
        endif()
    endfunction()

    add_executable(L4D2Helper WIN32 windows/main.cpp)
    configure_win32_ui(L4D2Helper)
    if(MINGW)
        target_link_options(L4D2Helper PRIVATE -municode)
    endif()
    install(TARGETS L4D2Helper RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

    if(BUILD_TESTING)
        add_executable(gui_smoke windows/smoke.cpp)
        configure_win32_ui(gui_smoke)
    endif()
elseif(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    add_library(appkit_ui STATIC macos/AppDelegate.mm)
    target_compile_options(appkit_ui PUBLIC -fobjc-arc)
    target_link_libraries(appkit_ui PUBLIC relay "-framework Cocoa")

    add_executable(L4D2Helper MACOSX_BUNDLE macos/main.mm)
    # This icon uses Icon Composer 2 refractivity. Older Xcode and CLT-only builds use the ICNS.
    execute_process(COMMAND xcodebuild -version OUTPUT_VARIABLE xcode_version
        RESULT_VARIABLE xcode_result ERROR_QUIET)
    string(REGEX MATCH "^Xcode ([0-9]+)" xcode_match "${xcode_version}")
    set(xcode_major "${CMAKE_MATCH_1}")
    set(icon_package "${CMAKE_CURRENT_SOURCE_DIR}/macos/L4D2Helper.icon")
    file(GLOB_RECURSE icon_sources CONFIGURE_DEPENDS "${icon_package}/*")
    if(xcode_result STREQUAL "0" AND xcode_major GREATER_EQUAL 27 AND icon_sources)
        set(icon_dir "${CMAKE_CURRENT_BINARY_DIR}/app-icon")
        set(app_icons "${icon_dir}/Assets.car" "${icon_dir}/L4D2Helper.icns")
        add_custom_command(OUTPUT ${app_icons}
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${icon_dir}"
            COMMAND xcrun actool --compile "${icon_dir}" --platform macosx
                --minimum-deployment-target 12.0 --target-device mac --app-icon L4D2Helper
                --output-partial-info-plist "${icon_dir}/partial.plist" "${icon_package}"
            DEPENDS ${icon_sources}
            BYPRODUCTS "${icon_dir}/partial.plist"
            VERBATIM)
        # CMake's bundle template includes CFBundleIconFile but lacks CFBundleIconName.
        set(icon_plist "${CMAKE_CURRENT_BINARY_DIR}/L4D2Helper.plist.in")
        execute_process(COMMAND /usr/bin/plutil -replace CFBundleIconName -string L4D2Helper
            -o "${icon_plist}" "${CMAKE_ROOT}/Modules/MacOSXBundleInfo.plist.in"
            RESULT_VARIABLE plist_result)
        if(NOT plist_result EQUAL 0)
            message(FATAL_ERROR "Could not prepare the macOS bundle Info.plist")
        endif()
        set_property(TARGET L4D2Helper PROPERTY MACOSX_BUNDLE_INFO_PLIST "${icon_plist}")
    else()
        set(app_icons icons/L4D2Helper.icns)
    endif()
    set_source_files_properties(${app_icons} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(L4D2Helper PRIVATE ${app_icons})
    target_link_libraries(L4D2Helper PRIVATE appkit_ui)
    set_target_properties(L4D2Helper PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER moe.cyanreco.L4D2Helper
        MACOSX_BUNDLE_ICON_FILE L4D2Helper.icns
        MACOSX_BUNDLE_BUNDLE_NAME "L4D2 IPv6 联机助手"
        MACOSX_BUNDLE_BUNDLE_VERSION 1.0.0
        MACOSX_BUNDLE_SHORT_VERSION_STRING 1.0.0)
    install(TARGETS L4D2Helper BUNDLE DESTINATION .)

    if(BUILD_TESTING)
        add_executable(gui_smoke macos/smoke_test.mm)
        target_link_libraries(gui_smoke PRIVATE appkit_ui)
    endif()
else()
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    function(add_helper_gui target source)
        add_executable(${target} ${source})
        target_link_libraries(${target} PRIVATE relay Qt6::Widgets)
        qt_add_resources(${target} "${target}_icon"
            PREFIX "/" FILES icons/256/l4d2-helper.png)
    endfunction()

    add_helper_gui(l4d2-helper freebsd/main.cpp)
    install(TARGETS l4d2-helper RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES freebsd/l4d2-helper.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    foreach(size IN ITEMS 16 22 24 32 48 64 128 256 512)
        install(FILES icons/${size}/l4d2-helper.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps)
    endforeach()

    if(BUILD_TESTING)
        add_helper_gui(gui_smoke freebsd/smoke.cpp)
    endif()
endif()

if(BUILD_TESTING)
    add_test(NAME gui_smoke COMMAND gui_smoke)
    set_tests_properties(gui_smoke PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
    if(NOT APPLE AND NOT WIN32)
        set_tests_properties(gui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()

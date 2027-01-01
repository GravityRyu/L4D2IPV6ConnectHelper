include(GNUInstallDirs)
find_package(Threads REQUIRED)
add_library(relay STATIC Relay.cpp)
target_include_directories(relay PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(relay PUBLIC Threads::Threads)

add_executable(socatCmdGenerator socatCmdGenerator.cpp)
target_link_libraries(socatCmdGenerator PRIVATE relay)
install(TARGETS socatCmdGenerator RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
    add_executable(relay_test ../tests/relay_test.cpp)
    target_link_libraries(relay_test PRIVATE relay)
    add_test(NAME relay_test COMMAND relay_test)
    set_tests_properties(relay_test PROPERTIES TIMEOUT 15)
endif()

if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    add_library(appkit_ui STATIC macos/AppDelegate.mm)
    target_compile_options(appkit_ui PUBLIC -fobjc-arc)
    target_link_libraries(appkit_ui PUBLIC relay "-framework Cocoa")

    add_executable(L4D2Helper MACOSX_BUNDLE macos/main.mm)
    target_link_libraries(L4D2Helper PRIVATE appkit_ui)
    set_target_properties(L4D2Helper PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER moe.cyanreco.L4D2Helper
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
    add_executable(l4d2-helper freebsd/main.cpp)
    target_link_libraries(l4d2-helper PRIVATE relay Qt6::Widgets)
    install(TARGETS l4d2-helper RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES freebsd/l4d2-helper.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

    if(BUILD_TESTING)
        add_executable(gui_smoke freebsd/smoke.cpp)
        target_link_libraries(gui_smoke PRIVATE relay Qt6::Widgets)
    endif()
endif()

if(BUILD_TESTING)
    add_test(NAME gui_smoke COMMAND gui_smoke)
    set_tests_properties(gui_smoke PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
    if(NOT APPLE)
        set_tests_properties(gui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()

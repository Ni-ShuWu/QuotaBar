find_package(Qt6 6.2 REQUIRED COMPONENTS Network Widgets Svg)
add_executable(quotabar main.cpp)
find_library(XCB_LIBRARY NAMES xcb REQUIRED)
target_link_libraries(quotabar PRIVATE parser Qt6::Network Qt6::Widgets Qt6::Svg ${XCB_LIBRARY})
file(GLOB provider_icons CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/assets/*.svg")
qt_add_resources(quotabar "providers" PREFIX "/icons" BASE "${PROJECT_SOURCE_DIR}/assets"
                 FILES ${provider_icons})
target_compile_definitions(quotabar PRIVATE QT_NO_KEYWORDS)

add_test(NAME linux_tray_demo COMMAND quotabar --self-test)
set_tests_properties(linux_tray_demo PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
add_executable(tokens_tests ../../tests/linux_tokens.cpp)
target_include_directories(tokens_tests PRIVATE ..)
target_link_libraries(tokens_tests PRIVATE Qt6::Core)
add_test(NAME linux_tokens COMMAND tokens_tests)
set_tests_properties(linux_tokens PROPERTIES TIMEOUT 15)

include(GNUInstallDirs)
install(TARGETS quotabar RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES quotabar.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES quotabar.svg DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
install(FILES "${PROJECT_SOURCE_DIR}/NOTICE.txt" "${PROJECT_SOURCE_DIR}/docs/linux.md"
              "${PROJECT_SOURCE_DIR}/docs/codexbar.md" "${PROJECT_SOURCE_DIR}/docs/cost.md"
              "${PROJECT_SOURCE_DIR}/docs/subscription.md"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/quotabar")

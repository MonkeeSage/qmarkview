cmake_minimum_required(VERSION 3.21)

project(qmarkview
    VERSION 1.1.0
    DESCRIPTION "Minimal Markdown viewer"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup(REQUIRES 6.5)

option(QMARKVIEW_SYNTAX_HIGHLIGHTING
    "Highlight fenced code blocks with KSyntaxHighlighting (if available)" ON)

qt_add_executable(qmarkview
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/markdownview.cpp
    src/markdownview.h
    src/settings.cpp
    src/settings.h
    src/settingsdialog.cpp
    src/settingsdialog.h
)

target_link_libraries(qmarkview PRIVATE Qt6::Widgets)

target_compile_definitions(qmarkview PRIVATE
    QMARKVIEW_VERSION="${PROJECT_VERSION}"
    QT_NO_CAST_FROM_ASCII
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(qmarkview PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(QMARKVIEW_SYNTAX_HIGHLIGHTING)
    find_package(KF6SyntaxHighlighting CONFIG QUIET)
    if(KF6SyntaxHighlighting_FOUND)
        target_sources(qmarkview PRIVATE
            src/codeblockhighlighter.cpp
            src/codeblockhighlighter.h
        )
        target_link_libraries(qmarkview PRIVATE KF6::SyntaxHighlighting)
        target_compile_definitions(qmarkview PRIVATE QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING)
        message(STATUS "Syntax highlighting: enabled (KF6SyntaxHighlighting ${KF6SyntaxHighlighting_VERSION})")
    else()
        message(STATUS "Syntax highlighting: disabled (KF6SyntaxHighlighting not found)")
    endif()
else()
    message(STATUS "Syntax highlighting: disabled (QMARKVIEW_SYNTAX_HIGHLIGHTING=OFF)")
endif()

# Code formatting: `cmake --build build --target format` (or format-check).
find_program(CLANG_FORMAT_EXECUTABLE NAMES clang-format)
if(CLANG_FORMAT_EXECUTABLE)
    file(GLOB_RECURSE QMARKVIEW_FORMAT_SOURCES CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.h
    )
    add_custom_target(format
        COMMAND ${CLANG_FORMAT_EXECUTABLE} -i ${QMARKVIEW_FORMAT_SOURCES}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Formatting sources with clang-format"
        VERBATIM
    )
    add_custom_target(format-check
        COMMAND ${CLANG_FORMAT_EXECUTABLE} --dry-run --Werror ${QMARKVIEW_FORMAT_SOURCES}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Checking source formatting with clang-format"
        VERBATIM
    )
endif()

# --- Tests -------------------------------------------------------------------

# Smoke tests: launch the app headless (offscreen) and verify basic behaviour.
# tests/run-alive.sh passes a GUI scenario when the app is still alive when a
# short timeout expires, and fails on crashes or unexpected early exits.

enable_testing()

# Keep persisted settings and font caches inside the build tree.
file(MAKE_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/test-config"
    "${CMAKE_CURRENT_BINARY_DIR}/test-cache")
set(QMARKVIEW_TEST_ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-config"
    "XDG_CACHE_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-cache")
set(QMARKVIEW_RUN_ALIVE ${CMAKE_CURRENT_SOURCE_DIR}/tests/run-alive.sh)

add_test(NAME version COMMAND qmarkview --version)
set_tests_properties(version PROPERTIES
    PASS_REGULAR_EXPRESSION "[0-9]+\\.[0-9]+\\.[0-9]+"
    ENVIRONMENT "${QMARKVIEW_TEST_ENVIRONMENT}")

add_test(NAME too-many-arguments COMMAND qmarkview a.md b.md)
set_tests_properties(too-many-arguments PROPERTIES
    WILL_FAIL TRUE
    ENVIRONMENT "${QMARKVIEW_TEST_ENVIRONMENT}")

add_test(NAME open-file
    COMMAND ${QMARKVIEW_RUN_ALIVE} 3 $<TARGET_FILE:qmarkview>
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/sample.md)
set_tests_properties(open-file PROPERTIES
    ENVIRONMENT "${QMARKVIEW_TEST_ENVIRONMENT}")

add_test(NAME stdin
    COMMAND ${QMARKVIEW_RUN_ALIVE} 3 --stdin
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/sample.md $<TARGET_FILE:qmarkview> -)
set_tests_properties(stdin PROPERTIES
    ENVIRONMENT "${QMARKVIEW_TEST_ENVIRONMENT}")

add_test(NAME missing-file
    COMMAND ${QMARKVIEW_RUN_ALIVE} 3 $<TARGET_FILE:qmarkview>
            ${CMAKE_CURRENT_BINARY_DIR}/no-such-file.md)
set_tests_properties(missing-file PROPERTIES
    ENVIRONMENT "${QMARKVIEW_TEST_ENVIRONMENT}")

install(TARGETS qmarkview RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/qmarkview.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/icons/hicolor
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons)

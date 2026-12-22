#
## Copyright (c) 2026, Jan Vidar Krey
#

find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

# Deliberately only the bridge: a test that could reach a core header would not
# be testing the isolation it is here to check.
add_executable(tst_bridge tst_bridge.cpp)
# quickdc::quickdc as well as the bridge, and only here: this is the test of the
# isolation layer, and part of that is checking that what the views work out for
# themselves still matches what the core decided.
target_link_libraries(tst_bridge PRIVATE qdcbridge quickdc::quickdc Qt6::Network Qt6::Test)

add_executable(tst_instance tst_instance.cpp)
target_link_libraries(tst_instance PRIVATE qdcbridge Qt6::Network Qt6::Test)

add_executable(tst_shell tst_shell.cpp)
target_link_libraries(tst_shell PRIVATE qdcgui Qt6::Test)

# A translation of one string, compiled as the program's are, for the loader to find;
# and English's plural forms, the real ones.
find_package(Qt6 COMPONENTS LinguistTools QUIET)
if(Qt6LinguistTools_FOUND)
    qt_add_lrelease(tst_shell TS_FILES data/i18n/quickdc_de.ts data/i18n/quickdc_pt_BR.ts data/i18n/quickdc_zh_CN.ts
        ${PROJECT_SOURCE_DIR}/translations/quickdc_en.ts
        NO_GLOBAL_TARGET)
    target_compile_definitions(tst_shell PRIVATE QDC_TEST_I18N="${CMAKE_CURRENT_BINARY_DIR}")
endif()

add_executable(tst_hubs tst_hubs.cpp)
target_link_libraries(tst_hubs PRIVATE qdcgui Qt6::Test)

add_executable(tst_transfers tst_transfers.cpp)
target_link_libraries(tst_transfers PRIVATE qdcgui Qt6::Test)

add_executable(tst_hublist tst_hublist.cpp)
target_link_libraries(tst_hublist PRIVATE qdcgui Qt6::Test)

add_executable(tst_settings tst_settings.cpp)
target_link_libraries(tst_settings PRIVATE qdcgui Qt6::Test)

# These two hand the bridges events of the core's own Api, so they see its headers.
# Linked only through qdcgui: naming the core's library a second time is a warning
# from Apple's linker, and a warning fails the build there.
foreach(target tst_shell tst_settings)
    target_include_directories(${target} PRIVATE
        $<TARGET_PROPERTY:quickdc::quickdc,INTERFACE_INCLUDE_DIRECTORIES>)
endforeach()

add_executable(tst_search tst_search.cpp)
target_link_libraries(tst_search PRIVATE qdcgui Qt6::Test)

add_executable(tst_richtext tst_richtext.cpp)
target_link_libraries(tst_richtext PRIVATE qdcgui Qt6::Test)

# The CommonMark examples are read at run time rather than compiled in: they are
# the specification's own data file, and a build should not have to be repeated to
# take a newer one.
add_executable(tst_markdown tst_markdown.cpp)
target_link_libraries(tst_markdown PRIVATE qdcgui Qt6::Test)
target_compile_definitions(tst_markdown PRIVATE
    QDC_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")

add_executable(tst_theme tst_theme.cpp)
target_link_libraries(tst_theme PRIVATE qdcgui Qt6::Test)

add_executable(tst_boards tst_boards.cpp)
target_link_libraries(tst_boards PRIVATE qdcgui Qt6::Test)

add_executable(tst_composer tst_composer.cpp)
target_link_libraries(tst_composer PRIVATE qdcgui Qt6::Test)

foreach(target tst_bridge tst_instance tst_shell tst_hubs tst_hublist tst_transfers tst_settings tst_search tst_richtext tst_markdown tst_theme tst_boards tst_composer)
    set_target_properties(${target} PROPERTIES
        AUTOMOC ON
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF)

    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endforeach()

# QtTest's output does not reach ctest on Windows, so there it goes to a file
# beside the test, which CI shows and keeps.
foreach(name bridge instance shell hubs hublist transfers settings search richtext markdown theme boards composer)
    if(WIN32)
        add_test(NAME ${name} COMMAND tst_${name} -o tst_${name}.txt,txt)
    else()
        add_test(NAME ${name} COMMAND tst_${name})
    endif()
endforeach()

# Not a program but a rule: see the script for which files may wait for the core.
# Windows runs it with Git's sh, as qdc's scenarios are (quickdc/cli/CMakeLists.txt).
if(NOT WIN32)
    add_test(NAME blocking
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/nothing-blocks-the-views.sh
                ${CMAKE_CURRENT_SOURCE_DIR}/..)
elseif(QUICKDC_SH)
    add_test(NAME blocking
        COMMAND ${QUICKDC_SH} ${CMAKE_CURRENT_SOURCE_DIR}/nothing-blocks-the-views.sh
                ${CMAKE_CURRENT_SOURCE_DIR}/..)
endif()

# For the server, and so with GNU find.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME release-feeds
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/release-feeds.sh ${CMAKE_CURRENT_SOURCE_DIR}/..)
    set_tests_properties(release-feeds PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME prune-symbols
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/prune-symbols.sh ${CMAKE_CURRENT_SOURCE_DIR}/..)
endif()

# Generous, because most of what these do is wait for the reactor: a job posted
# while it is in poll() is answered within a quarter of a second, and there are a
# good many of them.
set_tests_properties(bridge shell hubs hublist transfers settings search richtext markdown theme boards composer PROPERTIES TIMEOUT 120)

# The shell test builds real widgets and so needs a QApplication, which wants a
# display. Offscreen gives it one that does not, so the suite runs over ssh and
# on a build machine.
set_tests_properties(shell hubs hublist transfers settings search richtext markdown theme boards composer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(QUICKDC_SANITIZE)
    set_property(TEST bridge shell hubs hublist transfers settings search richtext markdown theme boards
        APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")
endif()

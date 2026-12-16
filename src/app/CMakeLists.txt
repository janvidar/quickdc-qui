#
## The application executable
## Copyright (c) 2026, Jan Vidar Krey
#

add_executable(quickdc-qui MACOSX_BUNDLE main.cpp diagnostics.cpp diagnostics.h)
set_target_properties(quickdc-qui PROPERTIES AUTOMOC ON)

set_target_properties(quickdc-qui PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF)

# A bundle of our own rather than the one CMake generates, for keys it has no
# variables for: NSLocalNetworkUsageDescription, without which the prompt macOS
# raises the first time this reaches a local address has nothing to say - and a
# bundle identifier of our own, which is what that decision is remembered against.
if(APPLE)
    # ---------------------------------------------------------------------
    # The icon
    #
    # Built here rather than committed, from the same drawing the Linux icon
    # is: one figure, and no second file to forget to update. sips and
    # iconutil are both part of macOS, so this needs nothing installed - but
    # neither can read an SVG, which is why the master beside them is a PNG
    # rendered from packaging/linux/app.svg (see packaging/macos/README.md).
    # ---------------------------------------------------------------------
    # What the bundle, the executable inside it and the icon are all called.
    # One name, because the three have to agree: the bundle directory is
    # <name>.app, the binary in Contents/MacOS is <name>, and CFBundleExecutable
    # has to name that binary or the bundle will not launch.
    #
    # "QuickDC" rather than "quickdc-qui", because on macOS this string is what
    # Finder shows in Applications - the same name the Linux desktop entry
    # carries - where the executable's name is an implementation detail.
    set(QUICKDC_QUI_BUNDLE_NAME "QuickDC")
    set(QUICKDC_QUI_ICNS_NAME "${QUICKDC_QUI_BUNDLE_NAME}")

    set(icon_master ${PROJECT_SOURCE_DIR}/packaging/macos/icon.png)
    set(iconset ${CMAKE_CURRENT_BINARY_DIR}/${QUICKDC_QUI_ICNS_NAME}.iconset)
    set(icns ${CMAKE_CURRENT_BINARY_DIR}/${QUICKDC_QUI_ICNS_NAME}.icns)

    # The sizes iconutil expects, each also at @2x. Anything missing is simply
    # absent from the result, and the Dock then scales whatever is nearest.
    set(icns_commands COMMAND ${CMAKE_COMMAND} -E make_directory ${iconset})
    foreach(size IN ITEMS 16 32 128 256 512)
        math(EXPR retina "${size} * 2")
        list(APPEND icns_commands
            COMMAND sips -z ${size} ${size} ${icon_master}
                    --out ${iconset}/icon_${size}x${size}.png
            COMMAND sips -z ${retina} ${retina} ${icon_master}
                    --out ${iconset}/icon_${size}x${size}@2x.png)
    endforeach()

    add_custom_command(
        OUTPUT ${icns}
        ${icns_commands}
        COMMAND iconutil --convert icns --output ${icns} ${iconset}
        DEPENDS ${icon_master}
        COMMENT "Building ${QUICKDC_QUI_ICNS_NAME}.icns"
        VERBATIM)

    # A source of the target rather than an install rule: this is what puts it
    # inside the bundle, where the plist's CFBundleIconFile can find it.
    target_sources(quickdc-qui PRIVATE ${icns})
    set_source_files_properties(${icns} PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources)

    # ---------------------------------------------------------------------
    # The bundle
    # ---------------------------------------------------------------------

    # Substituted here rather than by MACOSX_BUNDLE_INFO_PLIST, which resolves
    # the documented MACOSX_BUNDLE_* names and nothing else - and the icon name
    # and the deployment target are not among them.
    configure_file(Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)

    set_target_properties(quickdc-qui PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
        # Still set, because CMake reads this one itself when it signs.
        MACOSX_BUNDLE_GUI_IDENTIFIER "${QUICKDC_QUI_APP_ID}"
        OUTPUT_NAME "${QUICKDC_QUI_BUNDLE_NAME}")
endif()

# On Windows: a GUI program, so no console window comes up with it, called QuickDC
# as the bundle is, with the icon and version information in its resources.
if(WIN32)
    set(QUICKDC_QUI_ICO ${PROJECT_SOURCE_DIR}/packaging/windows/app.ico)
    configure_file(app.rc.in ${CMAKE_CURRENT_BINARY_DIR}/app.rc @ONLY)
    target_sources(quickdc-qui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/app.rc)
    set_target_properties(quickdc-qui PROPERTIES
        WIN32_EXECUTABLE ON
        OUTPUT_NAME QuickDC)
endif()

target_link_libraries(quickdc-qui PRIVATE qdcgui)

# ---------------------------------------------------------------------------
# Translations
#
# translations/quickdc_<language>.ts, compiled and embedded under :/i18n with Qt's
# own qtbase_<language>.qm beside each, for the buttons Qt draws itself - the
# packages deploy none of Qt's. update_translations brings every .ts up to date
# with the sources; translations/README.md says how to begin a new one.
# ---------------------------------------------------------------------------
find_package(Qt6 COMPONENTS LinguistTools QUIET)
file(GLOB QUICKDC_QUI_TS_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/translations/quickdc_*.ts)

if(Qt6LinguistTools_FOUND AND QUICKDC_QUI_TS_FILES)
    # English's file holds its plural forms and nothing else; see translations.h.
    set(english_ts ${PROJECT_SOURCE_DIR}/translations/quickdc_en.ts)
    set(language_ts ${QUICKDC_QUI_TS_FILES})
    list(REMOVE_ITEM language_ts ${english_ts})

    set(lupdate_commands "")
    if(language_ts)
        list(APPEND lupdate_commands
            COMMAND Qt6::lupdate src -no-obsolete -locations none -ts ${language_ts})
    endif()
    if(EXISTS ${english_ts})
        list(APPEND lupdate_commands
            COMMAND Qt6::lupdate src -no-obsolete -locations none -pluralonly -ts ${english_ts})
    endif()
    add_custom_target(update_translations ${lupdate_commands}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "Bringing translations/*.ts up to date with the sources"
        VERBATIM)

    qt_add_lrelease(quickdc-qui
        TS_FILES ${QUICKDC_QUI_TS_FILES}
        QM_FILES_OUTPUT_VARIABLE quickdc_qm_files)

    if(QT6_INSTALL_PREFIX AND QT6_INSTALL_TRANSLATIONS)
        set(qt_translations ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS})
    else()
        get_filename_component(qt_translations "${Qt6_DIR}/../../../translations" ABSOLUTE)
    endif()

    set(qtbase_qm_files "")
    foreach(ts IN LISTS QUICKDC_QUI_TS_FILES)
        get_filename_component(name ${ts} NAME_WE)
        string(REPLACE "quickdc_" "" language ${name})
        if(language STREQUAL "en")
            continue()
        endif()
        set(qtbase ${qt_translations}/qtbase_${language}.qm)
        if(EXISTS ${qtbase})
            configure_file(${qtbase} ${CMAKE_CURRENT_BINARY_DIR}/qtbase_${language}.qm COPYONLY)
            list(APPEND qtbase_qm_files ${CMAKE_CURRENT_BINARY_DIR}/qtbase_${language}.qm)
        endif()
    endforeach()

    qt_add_resources(quickdc-qui "translations"
        PREFIX /i18n
        BASE ${CMAKE_CURRENT_BINARY_DIR}
        FILES ${quickdc_qm_files} ${qtbase_qm_files})
endif()

# The handler goes beside the executable, where diagnostics.cpp looks for it: in
# the bundle's Contents/MacOS on macOS, beside QuickDC.exe on Windows.
if(QUICKDC_QUI_CRASH_REPORTS)
    target_sources(quickdc-qui PRIVATE crashtransport.cpp crashtransport.h)
    target_link_libraries(quickdc-qui PRIVATE sentry::sentry qdccrashpost)
    target_compile_definitions(quickdc-qui PRIVATE
        QUICKDC_QUI_CRASH_REPORTS=1
        QUICKDC_QUI_CRASH_DSN="${QUICKDC_QUI_CRASH_DSN}")
    add_dependencies(quickdc-qui crashpad_handler)
    add_custom_command(TARGET quickdc-qui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:crashpad_handler> $<TARGET_FILE_DIR:quickdc-qui>
        VERBATIM)
endif()

# The identity and the version as the compiler sees them. Only main.cpp needs
# either, and only to tell the desktop what it is looking at, so they are
# defined on the executable rather than anywhere a view could reach them.
target_compile_definitions(quickdc-qui PRIVATE
    QUICKDC_QUI_APP_ID="${QUICKDC_QUI_APP_ID}"
    QUICKDC_QUI_VERSION_STRING="${QUICKDC_QUI_VERSION_STRING}"
    QUICKDC_QUI_CHANNEL="${QUICKDC_UPDATE_CHANNEL}")

if(QUICKDC_QUI_INSTALL)
    install(TARGETS quickdc-qui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(quickdc-qui PRIVATE -Wall -Wextra)
endif()

# QUICKDC_QUI_BUNDLE_TOR: tor/ beside the executable, where TorProcess::bundled()
# looks - Contents/MacOS in the bundle. Fetched once per Tor version (--keep).
if(QUICKDC_QUI_BUNDLE_TOR)
    if(APPLE)
        if(CMAKE_OSX_ARCHITECTURES MATCHES ";")
            set(tor_platform macos-universal)
        elseif(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64"
               OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "x86_64"))
            set(tor_platform macos-x86_64)
        else()
            set(tor_platform macos-aarch64)
        endif()
    elseif(WIN32)
        set(tor_platform windows-x86_64)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
        set(tor_platform linux-x86_64)
    endif()

    find_program(QUICKDC_QUI_SH NAMES sh bash DOC "A POSIX shell, for packaging/tor/fetch.sh")
    if(NOT tor_platform)
        message(WARNING "QUICKDC_QUI_BUNDLE_TOR: the Tor Project has no expert bundle for ${CMAKE_SYSTEM_PROCESSOR}")
    elseif(NOT QUICKDC_QUI_SH)
        message(WARNING "QUICKDC_QUI_BUNDLE_TOR: no sh to run packaging/tor/fetch.sh with")
    else()
        add_custom_command(TARGET quickdc-qui POST_BUILD
            COMMAND ${QUICKDC_QUI_SH} ${PROJECT_SOURCE_DIR}/packaging/tor/fetch.sh --keep
                    ${tor_platform} $<TARGET_FILE_DIR:quickdc-qui>/tor
            COMMENT "Tor beside quickdc-qui (${tor_platform})"
            VERBATIM)
    endif()
endif()

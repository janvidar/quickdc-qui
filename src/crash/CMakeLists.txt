#
## How crash reports are sent: through samurai, by the application and by
## Crashpad's handler alike. Only with QUICKDC_QUI_CRASH_REPORTS.
## Copyright (c) 2026, Jan Vidar Krey
#

add_library(qdccrashpost STATIC post.cpp post.h)
set_target_properties(qdccrashpost PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF)
target_include_directories(qdccrashpost PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# PRIVATE, so that samurai's compile options stay out of Crashpad, which has
# others of its own.
target_link_libraries(qdccrashpost PRIVATE samurai::samurai)

# Crashpad has no option for another transport, so the source of its own is
# swapped for ours: libcurl, NSURLSession or WinHTTP, by platform.
get_target_property(sources crashpad_util SOURCES)
set(kept ${sources})
list(FILTER kept EXCLUDE REGEX "http_transport_(libcurl\\.cc|socket\\.cc|mac\\.mm|win\\.cc)$")
list(LENGTH sources before)
list(LENGTH kept after)
math(EXPR removed "${before} - ${after}")
if(NOT removed EQUAL 1)
    message(FATAL_ERROR "Expected one HTTP transport in crashpad_util, found ${removed}")
endif()
set_target_properties(crashpad_util PROPERTIES SOURCES "${kept}")
target_sources(crashpad_util PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/crashpad_transport.cc)
# For this build only: crashpad_util is in an export set, which this is not.
target_link_libraries(crashpad_util PRIVATE $<BUILD_INTERFACE:qdccrashpost>)

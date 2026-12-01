#
## Copyright (c) 2026, Jan Vidar Krey
#

# The isolation layer between the core and the views. Everything above this
# links it and includes nothing else.
add_subdirectory(core)

add_subdirectory(gui)
if(QUICKDC_QUI_CRASH_REPORTS)
    add_subdirectory(crash)
endif()
add_subdirectory(app)

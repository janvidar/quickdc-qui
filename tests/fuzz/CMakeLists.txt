#
## The interface's fuzzer, beside the core's: see quickdc/core/test/fuzz.
#

add_executable(fuzz_markdown fuzz_markdown.cpp)
target_link_libraries(fuzz_markdown PRIVATE qdcgui)
target_link_options(fuzz_markdown PRIVATE -fsanitize=fuzzer)
set_target_properties(fuzz_markdown PROPERTIES
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fuzz)
add_dependencies(fuzzers fuzz_markdown)

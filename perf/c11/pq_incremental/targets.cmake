add_executable(pq-corpus EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/corpus.cpp")
target_compile_options(pq-corpus PRIVATE -Wall -Wextra -ffp-contract=off)
target_link_libraries(pq-corpus PRIVATE pld_eval pld_render_tier0_overlay)
set_target_properties(pq-corpus PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

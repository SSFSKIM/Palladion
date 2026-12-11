# The GPU layer's tests (GPU work: the mini or the L4 only; see spikes/gpulayer/notes/STATUS.md).
add_executable(pgl_smoke_test smoke_test.cpp)
pgl_shader(pgl_smoke_test smoke.slang)
pgl_shader(pgl_smoke_test smoke_tex.slang)
pgl_shader(pgl_smoke_test smoke_gpu_sized.slang)
pgl_shader(pgl_smoke_test smoke_legacy.slang)
target_compile_options(pgl_smoke_test PRIVATE -Wall -Wextra)
target_link_libraries(pgl_smoke_test PRIVATE pgl GTest::gtest_main)
set_target_properties(pgl_smoke_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The derivation without a GPU.
add_executable(pgl_sync_test sync_test.cpp)
target_include_directories(pgl_sync_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src")
target_compile_options(pgl_sync_test PRIVATE -Wall -Wextra)
target_link_libraries(pgl_sync_test PRIVATE pgl GTest::gtest_main)
add_test(NAME pgl_sync_test COMMAND pgl_sync_test)

# What the validation layer can check of the Vulkan backend (GPU work: the L4 only; notes/vulkan.md).
add_executable(pgl_vk_validation_test vk_validation_test.cpp)
pgl_shader(pgl_vk_validation_test smoke.slang NAME vksmoke)
pgl_shader(pgl_vk_validation_test smoke_tex.slang NAME vksmoke_tex)
pgl_shader(pgl_vk_validation_test smoke_gpu_sized.slang NAME vksmoke_gpu_sized)
target_compile_options(pgl_vk_validation_test PRIVATE -Wall -Wextra)
target_link_libraries(pgl_vk_validation_test PRIVATE pgl GTest::gtest_main)
set_target_properties(pgl_vk_validation_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Rule 1 over random frame graphs with an inserted package kernel, and the package kernel's capability scan.
add_executable(pgl_graph_test graph_test.cpp)
pgl_shader(pgl_graph_test graph.slang)
pgl_shader(pgl_graph_test package.slang)
target_compile_options(pgl_graph_test PRIVATE -Wall -Wextra)
target_link_libraries(pgl_graph_test PRIVATE pgl GTest::gtest_main)
set_target_properties(pgl_graph_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Whether each backend contracts float arithmetic, as emitted and pinned off.
add_executable(pgl_contract_test contract_test.cpp)
pgl_shader(pgl_contract_test contract.slang)
pgl_shader(pgl_contract_test contract.slang NAME contract_nc NO_CONTRACT)
target_compile_options(pgl_contract_test PRIVATE -Wall -Wextra)
target_link_libraries(pgl_contract_test PRIVATE pgl GTest::gtest_main)
set_target_properties(pgl_contract_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

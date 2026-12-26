# What the CPU knows of lamps: their records and the table of reflected lobes (shaders/light/lamps.slang).
pld_library(pld_light SOURCES src/lamps.cpp)
pld_test(pld_light_gpu_test SOURCES tests/lamps_gpu_test.cpp DEPS pld_light pld_ir pld_light_check_shaders
  pld_light_check_exact_shaders pld_gpu_testkit LABELS gpu)
pld_test(pld_light_layers_gpu_test SOURCES tests/layers_gpu_test.cpp DEPS pld_light pld_light_layers_check_shaders pld_gpu_testkit LABELS gpu)
pld_test(pld_light_strand_gpu_test SOURCES tests/strand_gpu_test.cpp DEPS pld_light_strand_check_shaders pld_gpu_testkit LABELS gpu)
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_light_gpu_test pld_light_layers_gpu_test pld_light_strand_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()

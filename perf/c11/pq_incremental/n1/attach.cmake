# Pass as CMAKE_PROJECT_Palladion_INCLUDE in a private build.
cmake_language(DEFER CALL include "${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1/target.cmake")

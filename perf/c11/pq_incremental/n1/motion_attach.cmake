# Private base 363611a9d already loads group.cmake in regions/. Defer
# this target until those SHA-checked arithmetic fragments exist.
cmake_language(DEFER CALL include "${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1/motion.cmake")

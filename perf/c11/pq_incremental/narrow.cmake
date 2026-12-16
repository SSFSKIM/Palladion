# For the private staging directory build/pq-price on the N1 M4 pin,
# not the earlier Worker comparison or the live engine checkout.
cmake_language(DEFER CALL include "${CMAKE_SOURCE_DIR}/build/pq-price/price.cmake")

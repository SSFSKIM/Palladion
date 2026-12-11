# spikes/tier0n/ — the native Tier 0 measurement spike (branch spike/tier0-native, never landed).
# Each workstream adds its own subdirectory below; everything links production Tier 0 as the oracle.
add_subdirectory(common)
foreach(ws cpu gpu g1 h1 fxp g2 g2diff cpux)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${ws}/CMakeLists.txt")
    add_subdirectory(${ws})
  endif()
endforeach()

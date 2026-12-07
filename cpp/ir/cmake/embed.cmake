# cmake -DIN=<file> -DOUT=<file.cpp> -DNAME=<symbol> -P embed.cmake
# Writes a C++ source defining palladion::ir::generated::<NAME>[] with IN's bytes.
file(READ "${IN}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${OUT}.tmp"
  "// Generated from ${NAME}'s source by cpp/ir/cmake/embed.cmake; do not edit.\n"
  "#include <cstddef>\n#include <cstdint>\n"
  "namespace palladion::ir::generated {\n"
  "alignas(16) extern const std::uint8_t ${NAME}[] = {${bytes}};\n"
  "extern const std::size_t ${NAME}Size = sizeof(${NAME});\n"
  "}  // namespace palladion::ir::generated\n")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")

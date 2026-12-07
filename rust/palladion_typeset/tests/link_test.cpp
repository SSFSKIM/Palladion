#include "palladion_typeset.h"

#include <gtest/gtest.h>

#include <string_view>

TEST(TypesetLink, CInterface) {
  EXPECT_EQ(pld_typeset_abi_version(), 1u);
  constexpr std::string_view s = "\xe2\x88\x82x";  // "∂x"
  EXPECT_EQ(pld_typeset_utf8_len(reinterpret_cast<const uint8_t*>(s.data()), s.size()), 4);
  const uint8_t bad[] = {0xff};
  EXPECT_EQ(pld_typeset_utf8_len(bad, 1), -1);
}

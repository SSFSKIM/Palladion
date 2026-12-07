#include "palladion/media/media.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(MediaStub, Links) { EXPECT_EQ(palladion::media::module_name(), "media"); }

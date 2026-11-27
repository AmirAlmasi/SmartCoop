#include <gtest/gtest.h>

#include "../embedded/header/test.hpp"

TEST(SumTest, AddsPositiveNumbers) { EXPECT_EQ(sum(2, 3), 5); }

TEST(SumTest, HandlesNegativeNumbers) { EXPECT_EQ(sum(-2, 1), -1); }

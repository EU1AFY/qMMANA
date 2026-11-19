#pragma once

#include <gtest/gtest.h>
#include <string_view>

namespace
{

class OutOfRangeExpression : public testing::TestWithParam<std::string_view>
{
};

} // namespace

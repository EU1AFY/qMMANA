#pragma once

#include <gtest/gtest.h>
#include <string_view>
#include <vector>

namespace
{

using Arguments = std::vector<std::string_view>;

class InvalidCommandLine : public testing::TestWithParam<Arguments>
{
};

} // namespace

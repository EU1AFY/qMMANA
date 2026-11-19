#pragma once

#include <gtest/gtest.h>

namespace
{

class MaaFixture : public testing::TestWithParam<const char*>
{
};

} // namespace

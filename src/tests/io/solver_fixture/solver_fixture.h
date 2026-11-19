#pragma once

#include <gtest/gtest.h>

namespace
{

class SolverFixture : public testing::TestWithParam<const char*>
{
};

} // namespace

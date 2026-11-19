#pragma once

#include "equivalent_fixture_pair.h"
#include <gtest/gtest.h>

namespace
{

class EquivalentSolverFixture : public testing::TestWithParam<EquivalentFixturePair>
{
};

} // namespace

#pragma once

#include "composite_terminator_case.h"
#include <gtest/gtest.h>

namespace
{

class CompositeMaaTerminator : public testing::TestWithParam<CompositeTerminatorCase>
{
};

} // namespace

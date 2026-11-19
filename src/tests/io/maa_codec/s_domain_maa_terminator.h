#pragma once

#include "s_domain_terminator_case.h"
#include <gtest/gtest.h>

namespace
{

class SDomainMaaTerminator : public testing::TestWithParam<SDomainTerminatorCase>
{
};

} // namespace

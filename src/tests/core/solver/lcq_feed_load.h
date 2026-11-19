#pragma once

#include "lcq_case.h"
#include <gtest/gtest.h>

namespace
{

class LcqFeedLoad : public testing::TestWithParam<LcqCase>
{
};

} // namespace

#pragma once

#include <gtest/gtest.h>

namespace
{

enum class NonrepresentableEdit
{
    inactive_stack_spacing,
    design_frequency_with_stale_spacing,
    composite_remainder,
    unused_load_coefficient,
    carriage_return_in_comments
};

class NonrepresentableMaa : public testing::TestWithParam<NonrepresentableEdit>
{
};

} // namespace

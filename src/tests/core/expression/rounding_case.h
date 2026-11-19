#pragma once

#include <string_view>

namespace
{

struct RoundingCase
{
    std::string_view expression;
    int signed_value;
    int absolute_value;
};

} // namespace

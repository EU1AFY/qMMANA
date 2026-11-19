#pragma once

#include <locale>

namespace
{

class CommaDecimalPoint : public std::numpunct<char>
{
protected:
    char do_decimal_point() const override
    {
        return ',';
    }
};

} // namespace

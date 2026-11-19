#pragma once

#include <stdexcept>

namespace qmmana::legacy
{

class NumericalError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

} // namespace qmmana::legacy

#pragma once

#include <stdexcept>
#include <string>

namespace qmmana
{

enum class SolverErrorCode
{
    invalid_model, invalid_parameters, preparation_failed, insufficient_memory,
    numerical_failure, reentrant_call, cancelled
};

class SolverError : public std::runtime_error
{
public:
    SolverError(SolverErrorCode code, const std::string& message)
        : std::runtime_error(message), code_(code)
    {
    }

    [[nodiscard]] SolverErrorCode code() const noexcept
    {
        return code_;
    }

private:
    SolverErrorCode code_;
};

} // namespace qmmana

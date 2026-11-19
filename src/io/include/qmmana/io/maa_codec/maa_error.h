#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>

namespace qmmana
{

enum class MaaErrorCode
{
    invalid_text,
    invalid_syntax,
    limit_exceeded,
    invalid_model
};

class MaaError : public std::runtime_error
{
public:
    MaaError(MaaErrorCode code, std::size_t line, std::string field, std::string message);
    [[nodiscard]] MaaErrorCode code() const noexcept
    {
        return code_;
    }

    [[nodiscard]] std::size_t line() const noexcept
    {
        return line_;
    }

    [[nodiscard]] const std::string& field() const noexcept
    {
        return field_;
    }

private:
    MaaErrorCode code_;
    std::size_t line_; // One-based input line; zero for model/write errors.
    std::string field_;
};

} // namespace qmmana

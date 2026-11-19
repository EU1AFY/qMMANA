#pragma once

#include <cstddef>
#include <string_view>

namespace qmmana
{

struct ExpressionContext
{
    // The R token is the design wavelength in metres, formerly exeenv.rmd.
    // A positive finite value is required only when the expression uses R.
    double wavelength_m = 0.0;
};

inline constexpr std::size_t max_expression_length = 4096;
inline constexpr std::size_t max_expression_depth = 64;

// Locale-independent decimal/scientific numbers, + - * /, parentheses and
// case-insensitive R, I (inch), F (foot). Empty/whitespace-only input is zero.
// Division by zero preserves Calc's positive maximum-double sentinel.
// Invalid syntax/context or exceeded parser limits throw std::invalid_argument;
// non-finite arithmetic and numeric range errors throw std::out_of_range.
[[nodiscard]] double evaluate_expression(
    std::string_view expression, ExpressionContext context = {});

// CalcI: round half away from zero. CalcU: take the absolute value first, then
// round half upward. Both return int and throw std::out_of_range on overflow.
[[nodiscard]] int evaluate_integer_expression(
    std::string_view expression, ExpressionContext context = {});
[[nodiscard]] int evaluate_unsigned_expression(
    std::string_view expression, ExpressionContext context = {});

} // namespace qmmana

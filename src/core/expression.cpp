// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba
// Derived from MMANA, orig/ComLib.cpp: Calc, CalcI, CalcU.
//
// MMANA is free software: you can redistribute it and/or modify it under the
// terms of the GNU Lesser General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version. Distributed WITHOUT ANY WARRANTY; without even the
// implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
// See <https://www.gnu.org/licenses/> for the license terms.

#include <qmmana/core/expression.h>

#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <system_error>

namespace qmmana
{
namespace
{

bool is_space(char value) noexcept
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

double finite_result(double value)
{
    if (!std::isfinite(value))
    {
        throw std::out_of_range("Expression result is not finite");
    }

    return value;
}

class ExpressionParser
{
public:
    ExpressionParser(std::string_view expression, ExpressionContext context)
        : expression_(expression), context_(context)
    {
        if (expression.size() > max_expression_length)
        {
            throw std::invalid_argument("Expression exceeds the length limit");
        }
    }

    double evaluate()
    {
        skip_space();

        if (position_ == expression_.size())
        {
            return 0.0;
        }

        const double result = sum(0);
        skip_space();

        if (position_ != expression_.size())
        {
            throw std::invalid_argument("Unexpected text after expression");
        }

        return result;
    }

private:
    void skip_space() noexcept
    {
        while (position_ < expression_.size() && is_space(expression_[position_]))
        {
            ++position_;
        }
    }

    bool consume(char value) noexcept
    {
        skip_space();

        if (position_ < expression_.size() && expression_[position_] == value)
        {
            ++position_;
            return true;
        }

        return false;
    }

    double sum(std::size_t depth)
    {
        double result = product(depth);

        while (true)
        {
            if (consume('+'))
            {
                result = finite_result(result + product(depth));
            }
            else if (consume('-'))
            {
                result = finite_result(result - product(depth));
            }
            else
            {
                return result;
            }
        }
    }

    double product(std::size_t depth)
    {
        double result = unary(depth);

        while (true)
        {
            if (consume('*'))
            {
                result = finite_result(result * unary(depth));
            }
            else if (consume('/'))
            {
                const double divisor = unary(depth);
                result = divisor == 0.0 ? std::numeric_limits<double>::max()
                                        : finite_result(result / divisor);
            }
            else
            {
                return result;
            }
        }
    }

    double unary(std::size_t depth)
    {
        bool negative = false;

        while (true)
        {
            if (consume('-'))
            {
                negative = !negative;
            }
            else if (!consume('+'))
            {
                break;
            }
        }

        const double value = primary(depth);
        return negative ? -value : value;
    }

    double primary(std::size_t depth)
    {
        if (consume('('))
        {
            if (depth >= max_expression_depth)
            {
                throw std::invalid_argument("Expression exceeds the nesting limit");
            }

            const double value = sum(depth + 1);

            if (!consume(')'))
            {
                throw std::invalid_argument("Missing closing parenthesis");
            }

            return value;
        }

        skip_space();

        if (position_ == expression_.size())
        {
            throw std::invalid_argument("Missing expression operand");
        }

        const char token = expression_[position_];
        switch (token)
        {
        case 'r':
        case 'R':
            if (!std::isfinite(context_.wavelength_m) || context_.wavelength_m <= 0.0)
            {
                throw std::invalid_argument("R requires a positive finite wavelength");
            }

            ++position_;
            return context_.wavelength_m;
        case 'i':
        case 'I':
            ++position_;
            return 0.0254;
        case 'f':
        case 'F':
            ++position_;
            return 0.0254 * 12;
        }

        if ((token < '0' || token > '9') && token != '.')
        {
            throw std::invalid_argument("Invalid expression operand");
        }

        double value = 0.0;
        const char* const begin = expression_.data() + position_;
        const char* const end = expression_.data() + expression_.size();
        const auto parsed = std::from_chars(begin, end, value, std::chars_format::general);

        if (parsed.ec == std::errc::result_out_of_range)
        {
            throw std::out_of_range("Expression number is out of range");
        }

        if (parsed.ec != std::errc{})
        {
            throw std::invalid_argument("Invalid expression number");
        }

        position_ += static_cast<std::size_t>(parsed.ptr - begin);
        return finite_result(value);
    }

    std::string_view expression_;
    ExpressionContext context_;
    std::size_t position_ = 0;
};

int rounded_integer(double value)
{
    const double rounded = std::trunc(value >= 0.0 ? value + 0.5 : value - 0.5);

    if (rounded < static_cast<double>(std::numeric_limits<int>::min()) ||
        rounded > static_cast<double>(std::numeric_limits<int>::max()))
    {
        throw std::out_of_range("Expression integer is out of range");
    }

    return static_cast<int>(rounded);
}

} // namespace

double evaluate_expression(std::string_view expression, ExpressionContext context)
{
    return ExpressionParser(expression, context).evaluate();
}

int evaluate_integer_expression(std::string_view expression, ExpressionContext context)
{
    return rounded_integer(evaluate_expression(expression, context));
}

int evaluate_unsigned_expression(std::string_view expression, ExpressionContext context)
{
    return rounded_integer(std::abs(evaluate_expression(expression, context)));
}

} // namespace qmmana

#include "expression_arithmetic.h"
#include "expression_rounding.h"
#include "invalid_expression.h"
#include "out_of_range_expression.h"

#include <qmmana/core/expression.h>

#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{

TEST_P(ExpressionArithmetic, EvaluatesDecimalArithmeticWithLegacyPrecedence)
{
    const auto& sample = GetParam();

    EXPECT_DOUBLE_EQ(qmmana::evaluate_expression(sample.expression), sample.expected);
}

INSTANTIATE_TEST_SUITE_P(
    MaaNumbers,
    ExpressionArithmetic,
    testing::Values(
        ArithmeticCase{"", 0.0},
        ArithmeticCase{" \t\r\n", 0.0},
        ArithmeticCase{"14+0.15", 14.15},
        ArithmeticCase{"2+3*4", 14.0},
        ArithmeticCase{"(2+3)*4", 20.0},
        ArithmeticCase{"9-3-2", 4.0},
        ArithmeticCase{"24/3/2", 4.0},
        ArithmeticCase{"1e-3+2E+1", 20.001},
        ArithmeticCase{" +.25 * -2 ", -0.5},
        ArithmeticCase{"2*(3-(1+1))", 2.0}));

TEST(Expression, ConvertsInchesAndFeetCaseInsensitively)
{
    EXPECT_DOUBLE_EQ(qmmana::evaluate_expression("I+i"), 0.0508);
    EXPECT_DOUBLE_EQ(qmmana::evaluate_expression("F+f"), 0.6096);
}

TEST(Expression, UsesOnlyTheExplicitWavelengthContext)
{
    EXPECT_DOUBLE_EQ(qmmana::evaluate_expression("R/2", {20.0}), 10.0);
    EXPECT_DOUBLE_EQ(qmmana::evaluate_expression("r/2", {40.0}), 20.0);
    EXPECT_DOUBLE_EQ(qmmana::evaluate_expression("R/2", {20.0}), 10.0);
}

TEST(Expression, RejectsWavelengthTokenWithoutAUsableContext)
{
    EXPECT_THROW((void)qmmana::evaluate_expression("R"), std::invalid_argument);
    EXPECT_THROW((void)qmmana::evaluate_expression("R", {-1.0}), std::invalid_argument);
    EXPECT_THROW(
        (void)qmmana::evaluate_expression("R", {std::numeric_limits<double>::infinity()}),
        std::invalid_argument);
    EXPECT_THROW(
        (void)qmmana::evaluate_expression("R", {std::numeric_limits<double>::quiet_NaN()}),
        std::invalid_argument);
}

TEST_P(ExpressionRounding, PreservesCalcIAndCalcURounding)
{
    const auto& sample = GetParam();

    EXPECT_EQ(qmmana::evaluate_integer_expression(sample.expression), sample.signed_value);
    EXPECT_EQ(qmmana::evaluate_unsigned_expression(sample.expression), sample.absolute_value);
}

INSTANTIATE_TEST_SUITE_P(
    HalfBoundaries,
    ExpressionRounding,
    testing::Values(
        RoundingCase{"0.49", 0, 0},
        RoundingCase{"0.5", 1, 1},
        RoundingCase{"1.5", 2, 2},
        RoundingCase{"-0.49", 0, 0},
        RoundingCase{"-0.5", -1, 1},
        RoundingCase{"-1.5", -2, 2},
        RoundingCase{"10/4", 3, 3}));

TEST(Expression, ChecksIntegerRangeBeforeConversion)
{
    const std::string minimum = std::to_string(std::numeric_limits<int>::min());
    const std::string maximum = std::to_string(std::numeric_limits<int>::max());

    EXPECT_EQ(qmmana::evaluate_integer_expression(minimum), std::numeric_limits<int>::min());
    EXPECT_EQ(qmmana::evaluate_integer_expression(maximum), std::numeric_limits<int>::max());
    EXPECT_THROW((void)qmmana::evaluate_integer_expression(minimum + "-1"), std::out_of_range);
    EXPECT_THROW((void)qmmana::evaluate_integer_expression(maximum + "+1"), std::out_of_range);
    EXPECT_THROW((void)qmmana::evaluate_unsigned_expression(minimum), std::out_of_range);
}

TEST(Expression, PreservesPositiveMaximumDoubleForDivisionByZero)
{
    const double sentinel = std::numeric_limits<double>::max();

    EXPECT_EQ(qmmana::evaluate_expression("1/0"), sentinel);
    EXPECT_EQ(qmmana::evaluate_expression("-1/0"), sentinel);
    EXPECT_EQ(qmmana::evaluate_expression("0/0"), sentinel);
    EXPECT_THROW((void)qmmana::evaluate_integer_expression("1/0"), std::out_of_range);
}

TEST_P(InvalidExpression, RejectsTheEntireMalformedInput)
{
    EXPECT_THROW((void)qmmana::evaluate_expression(GetParam()), std::invalid_argument);
}

INSTANTIATE_TEST_SUITE_P(
    MalformedMaaNumbers,
    InvalidExpression,
    testing::Values(
        "1+", "(1+2", "1+2)", "()", "1e", "2foo", "2^3", "nan", "inf",
        "1,5", "1 2", "RR", "*2"));

TEST_P(OutOfRangeExpression, RejectsUnrepresentableNumbersAndArithmetic)
{
    EXPECT_THROW((void)qmmana::evaluate_expression(GetParam()), std::out_of_range);
}

INSTANTIATE_TEST_SUITE_P(
    NumericLimits,
    OutOfRangeExpression,
    testing::Values("1e309", "1e-9999", "1e308*2", "1e308+1e308"));

TEST(Expression, BoundsInputLengthWithoutSilentlyTruncatingIt)
{
    const std::string accepted(qmmana::max_expression_length, ' ');

    EXPECT_EQ(qmmana::evaluate_expression(accepted), 0.0);
    EXPECT_THROW((void)qmmana::evaluate_expression(accepted + "1"), std::invalid_argument);
}

TEST(Expression, BoundsParenthesisNesting)
{
    const std::string accepted =
        std::string(qmmana::max_expression_depth, '(') + "1" +
        std::string(qmmana::max_expression_depth, ')');

    EXPECT_EQ(qmmana::evaluate_expression(accepted), 1.0);
    EXPECT_THROW((void)qmmana::evaluate_expression("(" + accepted + ")"), std::invalid_argument);
}

} // namespace

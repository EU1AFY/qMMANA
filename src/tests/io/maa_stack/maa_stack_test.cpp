#include <qmmana/io/maa_stack.h>

#include <qmmana/io/maa_codec.h>

#include <gtest/gtest.h>

#include <string_view>

namespace
{

TEST(MaaStack, PreservesFormulaSpellingsOnlyOnUnchangedCopiedFields)
{
    constexpr std::string_view bytes =
        "Stack with expressions\n"
        "*\n"
        "14+0.15\n"
        "*** Wires ***\n"
        "1*1,1+1,1,2+2,0,0\n"
        "0-5,1+2,0,2+3,1+2,0,1e-3,10*2\n"
        "*** Sources ***\n"
        "1*1,0\n"
        "w1c,2*15,1+1\n"
        "*** Loads ***\n"
        "1*1,0\n"
        "w1b,1,10+7,20+3\n"
        "*** Segmentation ***\n"
        "400,40,2,1\n"
        "*** Environment ***\n"
        "0,0,0,50,120,60,0\n"
        "### Comments ###\n"
        "Original stack notes.\n";
    const auto document = qmmana::parse_maa(bytes);

    const auto expanded = qmmana::expand_maa_stack(document);

    ASSERT_EQ(expanded.model.wires.size(), 2U);
    EXPECT_DOUBLE_EQ(expanded.model.wires[0].y1_m, 1);
    EXPECT_DOUBLE_EQ(expanded.model.wires[1].y1_m, 5);
    EXPECT_FALSE(expanded.expressions.contains("wires/0/1"));
    EXPECT_FALSE(expanded.expressions.contains("wires/1/1"));
    EXPECT_FALSE(expanded.expressions.contains("sources/0/2"));
    EXPECT_FALSE(expanded.expressions.contains("sources/1/2"));
    EXPECT_FALSE(expanded.expressions.contains("wires/count"));
    EXPECT_FALSE(expanded.expressions.contains("sources/count"));
    EXPECT_FALSE(expanded.expressions.contains("loads/count"));
    EXPECT_FALSE(expanded.expressions.contains("stack/horizontal"));

    const auto reopened = qmmana::parse_maa(qmmana::serialize_maa(expanded));

    EXPECT_EQ(reopened.model, expanded.model);
    EXPECT_EQ(reopened.expressions.at("wires/0/0").expression, "0-5");
    EXPECT_EQ(reopened.expressions.at("wires/1/0").expression, "0-5");
    EXPECT_EQ(reopened.expressions.at("wires/1/7").expression, "10*2");
    EXPECT_EQ(reopened.expressions.at("sources/1/1").expression, "2*15");
    EXPECT_EQ(reopened.expressions.at("loads/1/2").expression, "10+7");
    EXPECT_EQ(reopened.expressions.at("frequency").expression, "14+0.15");
    EXPECT_EQ(document, qmmana::parse_maa(bytes));
}

} // namespace

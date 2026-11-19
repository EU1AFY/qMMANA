#pragma once

#include "mao_optimization_element.h"

#include <qmmana/core/optimization.h>

#include <span>

namespace qmmana::mao_detail
{

class MaoOptimizationVariables
{
public:
    MaoOptimizationVariables(const LegacyAntenna& antenna, std::span<const MaoVariable> variables);

    [[nodiscard]] double value(const LegacyAntenna& antenna, const MaoVariable& variable) const;
    void set(LegacyAntenna& antenna, const MaoVariable& variable, double value) const;
    [[nodiscard]] bool matches(const LegacyAntenna& antenna, const MaoVariable& variable, double value) const;

private:
    [[nodiscard]] double element_value(const AntennaModel& model, std::size_t element, std::size_t parameter) const;
    void set_element(AntennaModel& model, std::size_t element, std::size_t parameter, double value) const;

    std::vector<MaoOptimizationElement> elements_;
    std::size_t base_element_ = 0;
    double base_x_m_ = 0.0;
};

} // namespace qmmana::mao_detail

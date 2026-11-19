#pragma once

#include <qmmana/core/optimization.h>

namespace qmmana::mao_detail
{

struct MaoBandScore
{
    double score;
    double matching_value;
    double current_amperes;
};

[[nodiscard]] bool measures_current(const MaoTargets& targets) noexcept;
void validate_targets(const MaoTargets& targets, std::size_t wire_count);
[[nodiscard]] MaoBandScore score_band(const CalculationResult& result, const MaoTargets& targets,
    double reference_ohm, double current_amperes);

} // namespace qmmana::mao_detail

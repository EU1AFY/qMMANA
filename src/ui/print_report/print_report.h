#pragma once

#include <qmmana/core/frequency_sweep.h>

#include <QStringList>

#include <optional>
#include <span>

class QPagedPaintDevice;

namespace qmmana::ui
{

[[nodiscard]] bool has_printable_patterns(const CalculationResult& result, int component) noexcept;
[[nodiscard]] QStringList pattern_report_details(const QString& model_name, const CalculationResult& result,
                                                 int component, double reference_resistance, double reference_reactance);

// Render in the device's printable area. An empty page range prints the full
// report. Missing data and failures to start, advance, or finish painting throw.
void render_pattern_report(QPagedPaintDevice& device, const QString& model_name,
                           const CalculationResult& result, int component,
                           double reference_resistance, double reference_reactance);

void render_sweep_report(QPagedPaintDevice& device, const QString& model_name,
                         std::span<const FrequencySweepPoint> points, double swr_threshold,
                         double reference_resistance, double reference_reactance,
                         std::optional<double> matching_frequency_mhz = std::nullopt);

} // namespace qmmana::ui

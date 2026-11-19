#pragma once

#include <complex>

namespace qmmana
{

// Legacy MMANA L-section matching to a real reference impedance. At each
// evaluation frequency, MMANA scales the first reactance before calculating
// and scaling the second. The resulting impedance is at the source side.
class LNetworkMatch
{
public:
    // The design frequency and both resistances must be positive. All inputs
    // must be finite. Evaluation also permits a zero load resistance.
    // Invalid input throws std::invalid_argument. Unrepresentable arithmetic
    // or impedance throws std::overflow_error.
    LNetworkMatch(double frequency_mhz, double load_resistance_ohm, double load_reactance_ohm,
                  double reference_resistance_ohm);

    [[nodiscard]] std::complex<double> impedance_at(double frequency_mhz, double load_resistance_ohm,
                                                   double load_reactance_ohm) const;
    [[nodiscard]] double swr_at(double frequency_mhz, double load_resistance_ohm,
                                double load_reactance_ohm) const;

private:
    double frequency_mhz_;
    std::complex<double> design_load_;
    double reference_resistance_ohm_;
    double first_reactance_ohm_;
};

} // namespace qmmana

// Derived from MMANA MiniNec3.h, Copyright 1999-2013 Makoto Mori. LGPL-3.0-or-later.
#pragma once

#include "mininec.h"

#include <span>

namespace qmmana::legacy
{

// The matrix and near-field integrals use the same quadrature. Each task has
// its own scratch values and borrows the prepared geometry for the call.
class MininecCalculation::Kernel
{
public:
    explicit Kernel(MininecCalculation& input)
        : storage(input.storage.get()), pmax(input.pmax), N(input.N), G(input.G),
          P(input.P), P0(input.P0), W(input.W), W2(input.W2), SRM(input.SRM),
          M(input.M), S0(input.S0), PWR(input.PWR),
          aA(input.aA), aCA(input.aCA), aCB(input.aCB), aCG(input.aCG),
          aJ2(input.aJ2), aS(input.aS)
    {
    }

    void fill_diagonals(int first, int last, const std::stop_token& stop);
    std::array<std::complex<double>, 3> S875(
        bool magnetic, double x_m, double y_m, double z_m, double power_w);

private:
    void S28();
    void AccumulateReducedQuadraturePair(double node);
    void S56();
    void S66();
    void S75();
    void S87();
    void S102();
    void L113();
    void L135();

    NecStorage* const storage;
    const unsigned int pmax;
    const int N, G;
    const double P, P0, W, W2, SRM, M, S0, PWR;
    const std::span<const double> aA, aCA, aCB, aCG;
    const std::span<const std::array<int, 3>> aJ2;
    const std::span<const double> aS;

    // Gaussian quadrature nodes and weights, followed by the coefficients
    // of the elliptic integral approximation used by the exact kernel.
    static constexpr std::array<double, 15> aQ{
        0,
        .288675135,.5,.430568156,.173927423,.169990522,.326072577,
        .480144928,.050614268,.398333239,.111190517,
        .262766205,.156853323,.091717321,.181341892
    };
    static constexpr double C0 = 1.38629436112, C1 = 0.09666344259, C2 = 0.03590092383;
    static constexpr double C3 = 0.03742563713, C4 = 0.01451196212, C5 = 0.5;
    static constexpr double C6 = 0.12498593397, C7 = 0.06880248576;
    static constexpr double C8 = 0.0332835346, C9 = 0.00441787012;

    unsigned int IX1{}, IX2{};
    int I{}, I1{}, I2{}, I4{}, I5{};
    int J{}, J1{}, J2{}, J3{}, J8{}, J9{};
    int K{}, L{};
    int P1i{}, P2i{}, P3i{}, P4i{};
    double A1{}, A2{}, A3{}, A4{};
    double B{}, B1{};
    double D{}, D0{}, D1{}, D2{}, D3{};
    double FVS{}, F1{}, F2{}, F4{}, F5{}, F6{}, F7{}, F8{};
    double I6f{}, O2{}, P1{}, P2{}, P3{}, PK{};
    double S1{}, S2{}, S4{};
    double T{}, T1{}, T2{}, T3{}, T4{}, T5{}, T6{}, T7{};
    double U1{}, U2{}, U3{}, U4{}, U5{}, U6{}, U7{}, U8{};
    double V0{}, V1{}, V2{}, V3{}, W0{}, W1{};
    double X0{}, X1{}, X2{}, X3{}, X5{}, XX{};
    double Y0{}, Y1{}, Y2{}, Y3{}, Y5{}, YY{};
    double Z0{}, Z1{}, Z2{}, Z3{}, Z5{}, ZZ{};
    std::array<std::array<double, 3>, 7> aKf{};
};

} // namespace qmmana::legacy

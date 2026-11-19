// Copyright 1999-2013 Makoto Mori.
// Derived from MMANA MiniNec3.h; GNU LGPL version 3 or later.
#pragma once

#include "legacy.h"
#include "numerical_error.h"
#include "result.h"

#include <array>
#include <complex>
#include <format>
#include <memory>
#include <utility>
#include <vector>

namespace qmmana::legacy
{

struct FarFieldSample
{
    double zenith_deg{};
    double azimuth_deg{};
    double vertical_dbi{};
    double horizontal_dbi{};
    double total_dbi{};
};

struct NecStorage;

// Owns the working state for one prepare/solve/sample cycle.
class MininecCalculation
{
public:
    MininecCalculation();
    ~MininecCalculation();

    ENVDEF env{};
    EXEENV exeenv{};
    CRes res{};

    // The adapter retains the solver lock across preparation, solve and sampling.
    int InitNEC(int maximum);
    int InitAntData(ANTDEF* antenna);
    void CalCurrent();
    void CalCurrentDR();
    int GetPlusMax();
    void CalcNewPtn();

    double GetAcceptedPower();
    // Pulse numbers are one-based and wire numbers are zero-based.
    std::complex<double> PulseCurrent(int pulse);
    int PulseWire(int pulse);
    std::array<double, 3> PulsePosition(int pulse);
    FarFieldSample GetFarField(double zenith_deg, double azimuth_deg);
    std::array<std::complex<double>, 3> GetNearField(
        bool magnetic, double x_m, double y_m, double z_m, double power_w);

private:
    struct FieldStateGuard;

    void require_solution();
    void require_pulse(int pulse);

    // MSVC generates a slower matrix factorization loop when it inlines this logger.
    template <typename... Args>
#ifdef _MSC_VER
    __declspec(noinline)
#endif
    void Print(std::format_string<Args...> format, Args&&... args)
    {
        if (exeenv.CalcLog && exeenv.log)
            exeenv.log(std::format(format, std::forward<Args>(args)...));
    }

    void S28();
    void AccumulateReducedQuadraturePair(double node);
    void S56();
    void S66();
    void S75();
    void S87();
    void S102();
    void L113();
    void L135();
    void S184();
    void S196();
    void S497();
    void S572();
    void S607();
    void S621();
    std::array<std::complex<double>, 3> S875(
        bool magnetic, double x_m, double y_m, double z_m, double power_w);
    void S1299();

    std::unique_ptr<NecStorage> storage;
    std::vector<FarFieldSample>* far_samples{};

    unsigned int pmax{}; // Number of pulses in the calculation
    unsigned int IX1{};
    unsigned int IX2{};

    double HeightOff{};
    ANTDEF* pAp{};

    char Ac{};
    char Ic{};
    char Sc{};
    char Lc{};


    int I{}, I1{}, I2{}, I3{}, I4{}, I5{}, I6{};
    int J{}, J1{}, J2{}, J3{}, J8{}, J9{};
    int K{};
    int L{};
    int L1{}, L2{}, L3{}, L4{};
    int N{}, N1{}, N2{};
    int NA{}, NL{}, NM{}, NS{}, NR{}, NW{}, NZ{};
    int Ei{};
    int F5i{};
    int MA{}, MP{}, MW{}, MM{}, ML{};
    int G{};
    int Gi{};
    int TB{};
    int P1i{}, P2i{}, P3i{}, P4i{};

    double A1{}, A3{}, A4{};
    double AA{}, AC{};
    double B{}, B1{}, B2{}, B9{};
    double C{}, C0{}, C1{}, C2{}, C3{}, C4{}, C5{}, C6{}, C7{}, C8{}, C9{};
    double CRd{}, CI{}, CO{}, CT{};
    double D{}, D0{}, D1{}, D2{};
    double E{};
    double F{};
    double FLG{};
    double FVS{};
    double F1{}, F2{}, F3{}, F4{}, F5{}, F6{}, F7{}, F8{};
    double G0{};
    double H1{}, H2{}, H8{}, H9{};
    double LI{}, LR{};
    double M{};
    double O2{};
    double P{}, P0{}, P1{}, P2{}, P3{};
    double PK{};
    double Q1{}, Q2{};
    double PCT{}, PCTN{}, PWR{};
    double supplied_power_w{};
    double R{}, R1{}, R2{}, R3{};
    double RR{};
    double S{}, S0{}, S1{}, S2{}, S3{}, S4{}, S8{}, S9{};
    double X{}, X0{}, X1{}, X2{}, X3{}, X4{}, X5{};
    double XX{};
    double T{}, T1{}, T2{}, T3{}, T4{}, T5{}, T6{}, T7{}, T8{}, T9{};
    double U1{}, U2{}, U3{}, U4{}, U5{}, U6{}, U7{}, U8{};
    double V0{}, V1{}, V2{}, V3{}, V8{}, V9{};
    double VM{}, VP{};
    double W{}, W0{}, W1{}, W2{}, W6{}, W7{};
    double Y0{}, Y1{}, Y2{}, Y3{}, Y5{};
    double YY{};
    double Z0{}, Z1{}, Z2{}, Z3{}, Z4{}, Z5{}, Z6{}, Z7{}, Z8{};
    double ZA{}, ZC{}, ZZ{};
    double D3{};
    double SRM{};
    double A2{};

    double I1f{}, I2f{}, I3f{}, I6f{};
    double J1f{}, J2f{}, J3f{};
    double K9f{};

    /*Array*/
    std::array<std::array<double, 3>, 7> aKf{};
    std::array<double, 15> aQ{};

    /*    DIM A(50),CA(50),CB(50),CG(50),J1(50),J2(50,2),N(50,2),S(50)*/
    std::array<double, WZMAX + 1> aA{};
    std::array<double, WZMAX + 1> aCA{};
    std::array<double, WZMAX + 1> aCB{};
    std::array<double, WZMAX + 1> aCG{};
    std::array<int, WZMAX + 1> aJ1{};
    std::array<std::array<int, 3>, WZMAX + 1> aJ2{};
    std::array<std::array<int, 3>, WZMAX + 1> aN{};
    std::array<double, WZMAX + 1> aS{};
    /*    DIM LA(2,11,8),LP(11),LS(11)*/
    std::array<std::array<std::array<double, SMAX + 1>, LMAX + WMAX + 1>, 3> aLA{};
    std::array<int, LMAX + WMAX + 1> aLP{};
    std::array<int, LMAX + WMAX + 1> aLS{};
    /*    DIM H(6),T(6),U(6),V(6),Z1(6),Z2(6)*/
    std::array<double, EMAX + 1> aH{};
    std::array<double, EMAX + 1> aT{};
    std::array<double, EMAX + 1> aU{};
    std::array<double, EMAX + 1> aV{};
    std::array<double, EMAX + 1> aZ1{};
    std::array<double, EMAX + 1> aZ2{};
};

} // namespace qmmana::legacy

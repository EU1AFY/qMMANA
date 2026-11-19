// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba.
// Derived from MMANA ComLib.h/ComLib.cpp; GNU LGPL version 3 or later.
#pragma once

#include "geometry_error.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace qmmana::legacy
{

inline constexpr int WMAX = 512;
inline constexpr int WZMAX = 4096;
inline constexpr int CMAX = 64;
inline constexpr int LMAX = 100;
inline constexpr int EMAX = 15;
inline constexpr int PMAX = 8192;
inline constexpr int SMAX = 12;
inline constexpr int PTMAX = 10;
inline constexpr int PPMAX = 10;
inline constexpr std::size_t composite_wire_capacity = 2 * PPMAX + 2;
inline constexpr double PAI = 3.1415926535897932384626433832795;
inline constexpr double PAI2 = PAI * 2.0;
inline constexpr double light_speed_m_mhz = 299.792458;
inline constexpr double NULLV = 1.0e-99;
inline constexpr float NULLF = static_cast<float>(1.2345e-37);
inline constexpr double MAXDOUBLE = std::numeric_limits<double>::max();
template<class T> constexpr T ABS(T value)
{
    return value < 0 ? -value : value;
}

template<class T> constexpr int SGN(T value)
{
    return value < 0 ? -1 : value > 0 ? 1
                                      : 0;
}

template<class T> constexpr T SQR(T value)
{
    return value * value;
}

struct WDEF
{
    double X1{}, Y1{}, Z1{}, X2{}, Y2{}, Z2{}, R{};
    int SEG{}, PNo{}, PMax{};
};
struct CDEF
{
    std::string PLUS;
    int PLUSNo{};
    double EV{}, DEG{};
};
struct LDEF
{
    int TYPE{};
    std::string PLUS;
    int PLUSNo{}, SN{};
    std::array<double, SMAX> A{}, B{};
};
struct PDEF
{
    double RR{};
    std::array<double, PPMAX> L{}, R{};
    int Type{};
};
struct WZDEF
{
    double X1{}, Y1{}, Z1{}, X2{}, Y2{}, Z2{}, R{};
    int SEG{}, Wno{}, PNo{}, SNo{}, SMax{};
};
struct ANTDEF
{
    int Edit{}, Flag{};
    double fq{};
    int wmax{};
    std::array<WDEF, WMAX> wdef{};
    double cfq{};
    int cmax{}, cauto{};
    std::array<CDEF, CMAX> cdef{};
    int lenb{}, lmax{};
    std::array<LDEF, LMAX> ldef{};
    int pmax{};
    std::array<PDEF, PTMAX> pdef{};
    int wzmax{};
    std::array<WZDEF, WZMAX> wzdef{};
    double MinZ{}, RMD{};
    int DM1{}, DM2{}, EC{};
    double SC{};
    int StackVT{}, StackH{}, StackV{};
    double StackHW{}, StackVW{};
};
struct ENVDEF
{
    int type{};
    double antheight{};
    int mmax{}, mtype{}, gscrcnt{};
    double gscrr{};
    std::array<double, EMAX> rel{}, cond{}, intval{}, height{};
    int fbr{};
    double RO{}, JXO{};
    int WireRoss{}, pmax{}, FontSize{};
};

struct EXEENV
{
    bool CalcLog{};
    bool FixFreeAngle = true;
    int Wave = 3;
    std::function<void(std::string_view)> log;
};

void AddWZ(ANTDEF*, double, double, double, double, double, double, double, int, int);
int manual_segment_count(int requested, double length, double diameter, double frequency_mhz);
PDEF* FindPP(ANTDEF*, double);
std::size_t CombWire(std::span<WDEF, composite_wire_capacity>, const ANTDEF&, const PDEF&, const WDEF&);
bool SetWZ(ANTDEF*, const std::function<void(std::string_view)>& log);
int Str2PlusNo(const ANTDEF*, std::string_view);
void AdjPlusNo(ANTDEF*);
double GetWireLen(const WDEF&);
double GetWireRoss(ANTDEF*, WDEF*, int material);
void CalcParaZ(double&, double&, double, double, double, double);
double CalcSWR(double, double, double, double);
double GetDeg(double, double);
double GetNormal(double);

} // namespace qmmana::legacy

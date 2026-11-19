//Copyright+LGPL

//-----------------------------------------------------------------------------------------------------------------------------------------------
// Copyright 1999-9013 Makoto Mori
//-----------------------------------------------------------------------------------------------------------------------------------------------
// This file is part of MMANA.

// MMANA is free software: you can redistribute it and/or modify it under the terms of the GNU Lesser General Public License
// as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

// MMANA is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU Lesser General Public License for more details.

// You should have received a copy of the GNU Lesser General Public License along with MMANA.  If not, see
// <http://www.gnu.org/licenses/>.
//-----------------------------------------------------------------------------------------------------------------------------------------------

/*********************************************************************
    MININEC3 Convert by JE3HHT (Makoto.Mori) 1999.
*********************************************************************/
#include "legacy.h"
#include "mininec.h"
#include "rounding.h"
#include "result.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <memory>
#include <stdexcept>
#include <span>
#include <utility>
#include <vector>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#define QMMANA_MININEC_SSE2
#endif

#ifdef QMMANA_USE_SLEEF
#if !defined(QMMANA_MININEC_SSE2)
#error QMMANA_USE_SLEEF requires an x86 target with SSE2
#elif defined(__SSE2__)
#include <sleef.h>
#else
// SLEEF 3.9 uses the GNU feature macro even on MSVC x64.
#define __SSE2__ 1
#include <sleef.h>
#undef __SSE2__
#endif
#endif

namespace qmmana::legacy
{

using std::atan;
using std::cos;
using std::log;
using std::sin;
using std::sqrt;
#define    INT(c)    (((c)<0)?((int)((c)-1)):((int)(c)))

#define    IVSQ2    0.707106781186547524400844362104849
#define GETREF(a,b) ((pmax*static_cast<unsigned int>(a))+static_cast<unsigned int>(b))

static std::size_t checked_product(std::size_t left, std::size_t right)
{
    if (right != 0 && left > std::numeric_limits<std::size_t>::max() / right)
        throw std::length_error("MININEC allocation size overflow");

    return left * right;
}

struct MatrixMidpoint
{
    double x, y, z_sum;
};

struct ElectricFieldIntegrals
{
    double last_real, last_imag, first_real, first_imag;
};

struct NecStorage
{
    std::size_t capacity;
    std::vector<double> x, y, z, ci, cr, ef, l, m;
    std::vector<MatrixMidpoint> matrix_midpoints;
    std::vector<std::array<ElectricFieldIntegrals, 2>> electric_field_integrals;
    std::vector<int> connections, pi, wi, ei;
    std::vector<int> matrix_positions;
    std::vector<float> zr, zi;

    explicit NecStorage(std::size_t maximum)
        : capacity(maximum),
          x(WZMAX * 2 + maximum + 1), y(x.size()), z(x.size()),
          ci(maximum + 1), cr(ci.size()),
          ef(x.size()), l(ef.size()), m(ef.size()),
          matrix_midpoints(x.size()),
          connections(checked_product(ci.size(), 3)), pi(ci.size()), wi(ci.size()), ei(ef.size()),
          matrix_positions(ci.size()),
          zr(checked_product(ci.size(), ci.size())), zi(zr.size())
    {
        // Check the combined matrix byte estimate independently of element counts.
        (void)checked_product(zr.size(), 2 * sizeof(float));
    }

    int& connection(int pulse, int end) noexcept
    {
        return connections[static_cast<std::size_t>(pulse * 3 + end)];
    }
};

MininecCalculation::MininecCalculation() = default;
MininecCalculation::~MininecCalculation() = default;

static void require_positive_pivot(double value)
{
    if (!(value > 0.0) || !std::isfinite(value))
        throw NumericalError("MININEC matrix is singular or non-finite");
}

void MininecCalculation::require_solution()
{
    if (!storage || !pAp || N <= 0 || FLG != 2)
        throw std::logic_error("MININEC currents have not been calculated");
}

void MininecCalculation::require_pulse(int pulse)
{
    require_solution();

    if (pulse < 1 || pulse > N)
        throw std::out_of_range("MININEC pulse index is outside the solved model");
}

static void require_field_grid(std::initializer_list<int> counts)
{
    constexpr std::size_t maximum_samples = 1000000;
    std::size_t samples = 1;

    for (const int count : counts)
    {
        if (count < 1 || static_cast<std::size_t>(count) > maximum_samples / samples)
            throw std::invalid_argument("MININEC field grid exceeds one million samples");
        samples *= static_cast<std::size_t>(count);
    }
}

// Sampling uses the same numerical routines, with local output observers. S875
// reuses aH as magnetic-field scratch; restore it because S621 uses it for the
// physical ground heights. Grid and observer state are restored on exceptions.
struct MininecCalculation::FieldStateGuard
{
    MininecCalculation& calculation;
    std::vector<FarFieldSample>* saved_far = calculation.far_samples;
    double saved_za = calculation.ZA, saved_zc = calculation.ZC;
    double saved_aa = calculation.AA, saved_ac = calculation.AC;
    int saved_nz = calculation.NZ, saved_na = calculation.NA;
    std::array<double, EMAX + 1> saved_height = calculation.aH;

    explicit FieldStateGuard(MininecCalculation& owner) : calculation(owner)
    {
    }

    ~FieldStateGuard()
    {
        calculation.far_samples = saved_far;
        calculation.ZA = saved_za;
        calculation.ZC = saved_zc;
        calculation.AA = saved_aa;
        calculation.AC = saved_ac;
        calculation.NZ = saved_nz;
        calculation.NA = saved_na;
        calculation.aH = saved_height;
    }

    FieldStateGuard(const FieldStateGuard&) = delete;
    FieldStateGuard& operator=(const FieldStateGuard&) = delete;
};

static double POW(double d, int n)
{
    double dd = 1.0;

    if( n == 0 )
    {
        dd = 1.0;
    }
    else if( n > 0 )
    {
        for( dd = d, n--; n; n-- )
        {
            dd *= d;
        }
    }
    else if( n < 0 )
    {
        n = -n;

        for( dd = d, n--; n; n-- )
        {
            dd *= d;
        }

        dd = 1/dd;
    }

    return dd;
}

/*------------------------------------------------------------------
    ********** KERNEL EVALUATION OF INTEGRALS I2 & I3 **********
-------------------------------------------------------------------*/
void MininecCalculation::S28(void)
{
/*
S28  :S171,S173
*/
    if( K < 0 )
    {
        X3=V1+T*(X2-V1);
        Y3=V2+T*(Y2-V2);
        Z3=V3+T*(Z2-V3);
    }
    else
    {
        X3=X2+T*(V1-X2);
        Y3=Y2+T*(V2-Y2);
        Z3=Z2+T*(V3-Z2);
    }

    D3=X3*X3+Y3*Y3+Z3*Z3;

    /*    REM ----- MOD FOR SMALL RADIUS TO WAVELENGTH RATIO*/
    if( aA[static_cast<std::size_t>(P4i)]<=SRM )
    {
        D=sqrt(D3);
    }
    else
    {
        D=D3+A2;

        if( D > 0.0 )
            D=sqrt(D);

        /*    REM ----- CRITERIA FOR USING REDUCED KERNEL*/
        if( I6f != 0 )
        {
            /*    REM ----- EXACT KERNEL CALCULATION WITH ELLIPTIC INTEGRAL*/
            B=D3/(D3+4*A2);
            W0=C0+B*(C1+B*(C2+B*(C3+B*C4)));
            W1=C5+B*(C6+B*(C7+B*(C8+B*C9)));
            V0=(W0-W1*log(B))*sqrt(1-B);
            T3=T3+(V0+log(D3/(64*A2))/2)/P/aA[static_cast<std::size_t>(P4i)]-1/D;
        }
    }

    B1=D*W;
    /*    REM ----- EXP(-J*K*R)/R*/
    T3=T3+cos(B1)/D;
    T4=T4-sin(B1)/D;
}

#ifdef QMMANA_USE_SLEEF
void MininecCalculation::AccumulateReducedQuadraturePair(double node)
{
    const __m128d t = _mm_div_pd(_mm_set_pd(.5 - node, node + .5), _mm_set1_pd(F2));
    const bool reflected = K < 0;
    const auto coordinate = [t, reflected](double first, double last)
    {
        if (reflected)
            std::swap(first, last);

        return _mm_add_pd(_mm_set1_pd(first), _mm_mul_pd(t, _mm_set1_pd(last - first)));
    };
    const __m128d x = coordinate(X2, V1);
    const __m128d y = coordinate(Y2, V2);
    const __m128d z = coordinate(Z2, V3);
    __m128d squared = _mm_add_pd(_mm_add_pd(_mm_mul_pd(x, x), _mm_mul_pd(y, y)), _mm_mul_pd(z, z));

    if (!(aA[static_cast<std::size_t>(P4i)] <= SRM))
        squared = _mm_add_pd(squared, _mm_set1_pd(A2));

    const __m128d distance = _mm_sqrt_pd(squared);
    const auto trig = Sleef_sincosd2_u10(_mm_mul_pd(distance, _mm_set1_pd(W)));
    double real[2], imag[2];
    _mm_storeu_pd(real, _mm_div_pd(trig.y, distance));
    _mm_storeu_pd(imag, _mm_div_pd(trig.x, distance));

    // The low lane holds the first node. Add both contributions in scalar order.
    T3 = (T3 + real[0]) + real[1];
    T4 = (T4 - imag[0]) - imag[1];
}
#endif

void MininecCalculation::S56(void)
{
/*
    REM ***** PSI(P1,P2,P3) = T1 + J * T2 **********
    REM ----- ENTRIES REQUIRED FOR NEAR FIELD CALCULATION
*/
    X1=X0+P1*T5/2;
    Y1=Y0+P1*T6/2;
    Z1=Z0+P1*T7/2;
    P2i = (int)P2;
    X2=X1-storage->x[static_cast<std::size_t>(P2i)];
    Y2=Y1-storage->y[static_cast<std::size_t>(P2i)];
    Z2=Z1-K*storage->z[static_cast<std::size_t>(P2i)];
    P3i = (int)P3;
    V1=X1-storage->x[static_cast<std::size_t>(P3i)];
    V2=Y1-storage->y[static_cast<std::size_t>(P3i)];
    V3=Z1-K*storage->z[static_cast<std::size_t>(P3i)];
    L135();
}

void MininecCalculation::S66(void)
{
/*
S66  :S998
*/
    I4=INT(P2);
    I5=I4+1;
    X2=X0-(storage->x[static_cast<std::size_t>(I4)]+storage->x[static_cast<std::size_t>(I5)])/2;
    Y2=Y0-(storage->y[static_cast<std::size_t>(I4)]+storage->y[static_cast<std::size_t>(I5)])/2;
    Z2=Z0-K*(storage->z[static_cast<std::size_t>(I4)]+storage->z[static_cast<std::size_t>(I5)])/2;
    P3i = (int)P3;
    V1=X0-storage->x[static_cast<std::size_t>(P3i)];
    V2=Y0-storage->y[static_cast<std::size_t>(P3i)];
    V3=Z0-K*storage->z[static_cast<std::size_t>(P3i)];
    L135();
}

void MininecCalculation::S75(void)
{
/*
S75  :S991
*/
    P2i = (int)P2;
    X2=X0-storage->x[static_cast<std::size_t>(P2i)];
    Y2=Y0-storage->y[static_cast<std::size_t>(P2i)];
    Z2=Z0-K*storage->z[static_cast<std::size_t>(P2i)];
    I4=INT(P3);
    I5=I4+1;
    V1=X0-(storage->x[static_cast<std::size_t>(I4)]+storage->x[static_cast<std::size_t>(I5)])/2;
    V2=Y0-(storage->y[static_cast<std::size_t>(I4)]+storage->y[static_cast<std::size_t>(I5)])/2;
    V3=Z0-K*(storage->z[static_cast<std::size_t>(I4)]+storage->z[static_cast<std::size_t>(I5)])/2;
    L135();
}

void MininecCalculation::S87(void)
{
/*
    REM ----- ENTRIES REQUIRED FOR IMPEDANCE MATRIX CALCULATION
    REM ----- S(M) GOES IN (X1,Y1,Z1) FOR SCALAR POTENTIAL
    REM ----- MOD FOR SMALL RADIUS TO WAVE LENGTH RATIO
S87  :S283,S292,S300,S309
*/
    FVS=1;

    if( K >= 1 )
    {
        if( aA[static_cast<std::size_t>(P4i)]<=SRM )
        {
            if( ((P3==(P2+1)) && (P1==((P2+P3)/2))) )
            {
                T1=2*log(aS[static_cast<std::size_t>(P4i)]/aA[static_cast<std::size_t>(P4i)]);
                T2=-W*aS[static_cast<std::size_t>(P4i)];
                return;
            }
        }
    }

    I4=INT(P1);
    const auto& midpoint = storage->matrix_midpoints[static_cast<std::size_t>(I4)];
    X1 = midpoint.x;
    Y1 = midpoint.y;
    Z1 = midpoint.z_sum / 2;
    L113();
}

void MininecCalculation::S102(void)
{
/*
    REM ----- S(M) GOES IN (X1,Y1,Z1) FOR VECTOR POTENTIAL
    REM ----- MOD FOR SMALL RADIUS TO WAVE LENGTH RATIO
S102 :S252,S259
*/
    FVS=0;

    if( K >= 1 )
    {
        if( aA[static_cast<std::size_t>(P4i)] < SRM )
        {
            if( (I==J) && (P3==(P2+.5)) )
            {
                T1=log(aS[static_cast<std::size_t>(P4i)]/aA[static_cast<std::size_t>(P4i)]);
                T2=-W*aS[static_cast<std::size_t>(P4i)]/2;
                return;
            }
        }
    }

    P1i = (int)P1;
    X1=storage->x[static_cast<std::size_t>(P1i)];
    Y1=storage->y[static_cast<std::size_t>(P1i)];
    Z1=storage->z[static_cast<std::size_t>(P1i)];
    L113();
}

void MininecCalculation::L113(void)
{
/*
    REM ----- S(U)-S(M) GOES IN (X2,Y2,Z2)
L113 :L99
*/
    I4=INT(P2);

    if( ((double)I4)==P2 )
    {
        X2=storage->x[static_cast<std::size_t>(I4)]-X1;        /* P2 -> I4 by Mako    */
        Y2=storage->y[static_cast<std::size_t>(I4)]-Y1;        /* P2 -> I4 by Mako    */
        Z2=K*storage->z[static_cast<std::size_t>(I4)]-Z1;        /* P2 -> I4 by Mako    */
    }
    else
    {
        const auto& midpoint = storage->matrix_midpoints[static_cast<std::size_t>(I4)];
        X2 = midpoint.x - X1;
        Y2 = midpoint.y - Y1;
        Z2 = K * midpoint.z_sum / 2 - Z1;
    }

    /*    REM ----- S(V)-S(M) GOES IN (V1,V2,V3)*/
    I4=INT(P3);

    if( ((double)I4)==P3 )
    {
        V1=storage->x[static_cast<std::size_t>(I4)]-X1;        /* P3 -> I4 by Mako    */
        V2=storage->y[static_cast<std::size_t>(I4)]-Y1;        /* P3 -> I4 by Mako    */
        V3=K*storage->z[static_cast<std::size_t>(I4)]-Z1;        /* P3 -> I4 by Mako    */
    }
    else
    {
        const auto& midpoint = storage->matrix_midpoints[static_cast<std::size_t>(I4)];
        V1 = midpoint.x - X1;
        V2 = midpoint.y - Y1;
        V3 = K * midpoint.z_sum / 2 - Z1;
    }

    L135();
}

void MininecCalculation::L135(void)
{
    D0=X2*X2+Y2*Y2+Z2*Z2;

    /*    REM ----- MAGNITUDE OF S(V) - S(M)*/
    if( D0 > 0 )
        D0=sqrt(D0);
    D3=V1*V1+V2*V2+V3*V3;

    if( D3 > 0 )
        D3=sqrt(D3);
    /* REM ----- SQUARE OF WIRE RADIUS*/
    A2=aA[static_cast<std::size_t>(P4i)]*aA[static_cast<std::size_t>(P4i)];
    /* REM ----- MAGNITUDE OF S(V) - S(U)*/
    S4=(P3-P2)*aS[static_cast<std::size_t>(P4i)];
    /* REM ----- ORDER OF INTEGRATION*/
    /* REM ----- LTH ORDER GAUSSIAN QUADRATURE*/
    T1=0;
    T2=0;
    I6f=0;
    F2=1;
    L=7;
    T=(D0+D3)/aS[static_cast<std::size_t>(P4i)];

    // Retain the intermediate precision around Basic's strict quadrature cutoffs.
    constexpr double cutoff_window = 64 * std::numeric_limits<double>::epsilon();
    if (std::abs(T - 1.1) <= cutoff_window || std::abs(T - 6.0) <= cutoff_window ||
        std::abs(T - 10.0) <= cutoff_window)
    {
        const double first_distance = std::sqrt(squared_length(X2, Y2, Z2));
        const double second_distance = std::sqrt(squared_length(V1, V2, V3));
        T = divide_sum(first_distance, second_distance, aS[static_cast<std::size_t>(P4i)]);
    }

    if (T > 1.1)
    {
        if (T > 6)
            L = 3;

        if (T > 10)
            L = 1;
    }
    else if (FVS != -1)
    {
        const auto observation_wire = storage->wi[static_cast<std::size_t>(I)];
        const auto source_wire = storage->wi[static_cast<std::size_t>(J)];
        const auto& observation_ends = aJ2[static_cast<std::size_t>(observation_wire)];
        const auto& source_ends = aJ2[static_cast<std::size_t>(source_wire)];

        if (observation_ends[1] == source_ends[1] || observation_ends[1] == source_ends[2] ||
            observation_ends[2] == source_ends[1] || observation_ends[2] == source_ends[2])
        {
            const auto segment_wire = static_cast<std::size_t>(P4i);
            const double radius = aA[segment_wire];

            if (radius > SRM)
            {
                F2 = 2 * (P3 - P2);
                I6f = (1 - log(S4 / F2 / 8 / radius)) / P / radius;
            }
            else
            {
                const double length = aS[segment_wire];

                if (FVS == 1)
                {
                    T1 = 2 * log(length / radius);
                    T2 = -W * length;
                }
                else
                {
                    T1 = log(length / radius);
                    T2 = -W * length / 2;
                }

                return;
            }
        }
    }

    I5 = L + L;

    do
    {
        T3 = 0;
        T4 = 0;
        const double node = aQ[static_cast<std::size_t>(L)];

#ifdef QMMANA_USE_SLEEF
        if (I6f == 0)
            AccumulateReducedQuadraturePair(node);
        else
#endif
        {
            // The exact kernel adds its correction before each trigonometric contribution.
            T = (node + .5) / F2;
            S28();
            T = (.5 - node) / F2;
            S28();
        }

        L = L + 1;
        T1 = T1 + aQ[static_cast<std::size_t>(L)] * T3;
        T2 = T2 + aQ[static_cast<std::size_t>(L)] * T4;
        L = L + 1;
    } while (L < I5);

    T1 = S4 * (T1 + I6f);
    T2 = S4 * T2;
}

void MininecCalculation::S184(void)
{
/*
    REM ********** COMPLEX SQUARE ROOT **********
    REM ----- W6+I*W7=sqrt(Z6+I*Z7)
S184 :S629,S778
    T6=sqrt((ABS(Z6)+sqrt(Z6*Z6+Z7*Z7))/2)
    T7=ABS(Z7)/2/T6
    IF Z6<0 THEN L191
    W6=T6
    W7=T7
    IF Z7<0 THEN W7=-T7
    RETURN
L191 :L186
    W6=T7
    W7=T6
    IF Z7<0 THEN W7=-T6
    RETURN
*/
    T6=sqrt((ABS(Z6)+sqrt(Z6*Z6+Z7*Z7))/2);
    T7=ABS(Z7)/2/T6;

    if( Z6 < 0 )
    {
        W6=T7;
        W7=T6;

        if( Z7 < 0 )
            W7=-T6;
    }
    else
    {
        W6=T6;
        W7=T7;

        if( Z7 < 0 )
            W7=-T7;
    }
}

void MininecCalculation::S196(void)
{
    const std::span matrix_real{storage->zr};
    const std::span matrix_imag{storage->zi};
    const std::span current_real{storage->cr};
    const std::span current_imag{storage->ci};
    const std::span pivot{storage->pi};
    const std::span feed_pulse{storage->ei};
    const std::span excitation_real{storage->l};
    const std::span excitation_imag{storage->m};
    const std::span positions{storage->matrix_positions};
    const auto pulse_count = static_cast<std::size_t>(N);
    const auto source_count = static_cast<std::size_t>(NS);
    const auto matrix_norm = [&](std::size_t index)
    {
        const double re = matrix_real[index];
        const double im = matrix_imag[index];
        return re * re + im * im;
    };

    const bool solve_currents = FLG != 2;

    if (solve_currents && FLG != 1)
    {
        /*    REM ----- BEGIN MATRIX FILL TIME CALCULATION*/
    //    Print("BEGIN MATRIX FILL");
        Print("FILL MATRIX...");

        // The geometry already includes the corrections at connected wire ends.
        // Each pulse reads only the midpoints immediately before and after it.
        const auto save_midpoint = [&](std::size_t left)
        {
            const auto right = left + 1;
            storage->matrix_midpoints[left] = {
                (storage->x[left] + storage->x[right]) / 2,
                (storage->y[left] + storage->y[right]) / 2,
                storage->z[left] + storage->z[right]};
        };
        for (std::size_t pulse = 1; pulse <= pulse_count; ++pulse)
        {
            const int position = 2 * storage->wi[pulse] + static_cast<int>(pulse) - 1;
            positions[pulse] = position;
            save_midpoint(static_cast<std::size_t>(position - 1));
            save_midpoint(static_cast<std::size_t>(position));
        }

        /*    REM ----- ZERO IMPEDANCE MATRIX*/
        for( I = 1; I <= N; I++ )
        {
            IX1 = GETREF(I,1);
            std::fill_n(matrix_real.begin() + static_cast<std::ptrdiff_t>(IX1), N, 0.0F);
            std::fill_n(matrix_imag.begin() + static_cast<std::ptrdiff_t>(IX1), N, 0.0F);
        }

        // Fill one observation row at a time.
        for (I = 1; I <= N; I++)
        {
            const int observation_first = storage->connection(I, 1);
            const int observation_last = storage->connection(I, 2);
            I1 = ABS(observation_first);
            I2 = ABS(observation_last);
            const auto observation_first_wire = static_cast<std::size_t>(I1);
            const auto observation_last_wire = static_cast<std::size_t>(I2);
            const int observation_position = positions[static_cast<std::size_t>(I)];
            F4 = SGN(observation_first) * aS[observation_first_wire];
            F5 = SGN(observation_last) * aS[observation_last_wire];
            T5 = F4 * aCA[observation_first_wire] + F5 * aCA[observation_last_wire];
            T6 = F4 * aCB[observation_first_wire] + F5 * aCB[observation_last_wire];
            T7 = F4 * aCG[observation_first_wire] + F5 * aCG[observation_last_wire];

            if (observation_first == -observation_last)
                T7 = aS[observation_first_wire] * (aCG[observation_first_wire] + aCG[observation_last_wire]);

            const bool reusable_observation = I1 == I2 &&
                (aCA[observation_first_wire] + aCB[observation_first_wire] == 0 ||
                 observation_first == observation_last);

            for (J = 1; J <= N; J++)
            {
                const int source_first = storage->connection(J, 1);
                const int source_last = storage->connection(J, 2);
                J1 = ABS(source_first);
                J2 = ABS(source_last);
                const auto source_first_wire = static_cast<std::size_t>(J1);
                const auto source_last_wire = static_cast<std::size_t>(J2);
                const auto source_pulse = static_cast<std::size_t>(J);
                F4 = SGN(source_first);
                F5 = SGN(source_last);
                F6 = 1;
                F7 = 1;

                for (K = 1; K >= G; K -= 2)
                {
                    if (source_first == -source_last)
                    {
                        if (K < 0)
                            continue;

                        F6 = F4;
                        F7 = F5;
                    }

                    F8 = 0;
                    // Basic checks the two horizontal components separately for the source.
                    if (K >= 0 && reusable_observation && J1 == J2 &&
                        ((aCA[source_first_wire] == 0 && aCB[source_first_wire] == 0) ||
                         source_first == source_last))
                    {
                        if (I1 == J1)
                            F8 = 1;

                        if (I == J)
                            F8 = 2;
                    }

                    // A copied direct contribution still needs its symmetry checks.
                    if (K < 0 || matrix_real[GETREF(I, J)] == 0)
                    {
                        P1 = observation_position;
                        P2 = positions[source_pulse];
                        P3 = P2 + .5;
                        P4i = J2;
                        S102();
                        U1 = F5 * T1;
                        U2 = F5 * T2;

                        P3 = P2;
                        P2 = P2 - .5;
                        P4i = J1;

                        if (F8 < 2)
                            S102();

                        V1 = F4 * T1;
                        V2 = F4 * T2;

                        // Real and imaginary contributions of the vector potential.
                        X3 = U1 * aCA[source_last_wire] + V1 * aCA[source_first_wire];
                        Y3 = U1 * aCB[source_last_wire] + V1 * aCB[source_first_wire];
                        Z3 = (F7 * U1 * aCG[source_last_wire] + F6 * V1 * aCG[source_first_wire]) * K;
                        D1 = W2 * (X3 * T5 + Y3 * T6 + Z3 * T7);
                        X3 = U2 * aCA[source_last_wire] + V2 * aCA[source_first_wire];
                        Y3 = U2 * aCB[source_last_wire] + V2 * aCB[source_first_wire];
                        Z3 = (F7 * U2 * aCG[source_last_wire] + F6 * V2 * aCG[source_first_wire]) * K;
                        D2 = W2 * (X3 * T5 + Y3 * T6 + Z3 * T7);

                        P1 = P1 + .5;

                        if (F8 == 2)
                            P1 = P1 - 1;

                        P2 = P3;
                        P3 = P3 + 1;
                        P4i = J2;

                        if (F8 == 1)
                        {
                            U5 = F5 * U1 + T1;
                            U6 = F5 * U2 + T2;
                        }
                        else
                        {
                            S87();

                            if (F8 < 2)
                            {
                                U5 = T1;
                                U6 = T2;
                            }
                        }

                        // Gradient of the scalar potential.
                        if (F8 < 2)
                        {
                            P1 = P1 - 1;
                            S87();
                            U1 = (T1 - U5) / aS[source_last_wire];
                            U2 = (T2 - U6) / aS[source_last_wire];

                            P1 = P1 + 1;
                            P3 = P2;
                            P2 = P2 - 1;
                            P4i = J1;
                            S87();
                            U3 = T1;
                            U4 = T2;

                            if (F8 < 1)
                            {
                                P1 = P1 - 1;
                                S87();
                            }
                            else
                            {
                                T1 = U5;
                                T2 = U6;
                            }

                            U1 = U1 + (U3 - T1) / aS[source_first_wire];
                            U2 = U2 + (U4 - T2) / aS[source_first_wire];
                        }
                        else
                        {
                            U1 = (2 * T1 - 4 * U1 * F5) / aS[source_first_wire];
                            U2 = (2 * T2 - 4 * U2 * F5) / aS[source_first_wire];
                        }

                        IX1 = GETREF(I, J);
                        matrix_real[IX1] = static_cast<float>(matrix_real[IX1] + (K * (D1 + U1)));
                        matrix_imag[IX1] = static_cast<float>(matrix_imag[IX1] + (K * (D2 + U2)));
                    }

                    if (J < I || F8 == 0)
                        continue;

                    IX1 = GETREF(J, I);
                    IX2 = GETREF(I, J);
                    matrix_real[IX1] = matrix_real[IX2];
                    matrix_imag[IX1] = matrix_imag[IX2];

                    // Equal spacing lets the next pair reuse the same matrix entry.
                    P1 = J + 1;

                    if (P1 > N)
                        continue;

                    P1i = static_cast<int>(P1);
                    const int next_last = storage->connection(P1i, 2);

                    if (storage->connection(P1i, 1) != next_last)
                        continue;

                    if (next_last != source_last &&
                        (next_last != -source_last || aCA[source_last_wire] + aCB[source_last_wire] != 0))
                        continue;

                    P2 = I + 1;

                    if (P2 > N)
                        continue;

                    P1i = static_cast<int>(P1);
                    P2i = static_cast<int>(P2);
                    IX1 = GETREF(P1i, P2i);
                    IX2 = GETREF(I, J);
                    matrix_real[IX1] = matrix_real[IX2];
                    matrix_imag[IX1] = matrix_imag[IX2];
                }
            }

            PCT = I / N;
        }

        if (NL != 0)
        {
            F5 = 2 * P * F * 1000000;

            for (I = 1; I <= NL; I++)
            {
                const auto load = static_cast<std::size_t>(I);

                if (aLS[load] < 1)
                {
                    LR = aLA[1][load][1];
                    LI = aLA[2][load][1];
                    J = aLP[load];
                }
                else
                {
                    U1 = 0;
                    U2 = 0;
                    D1 = 0;
                    D2 = 0;
                    S = -1;

                    for (J = 0; J < aLS[load]; J += 2)
                    {
                        const auto even = static_cast<std::size_t>(J);
                        S = -S;
                        U1 = U1 + aLA[1][load][even] * S * POW(F5, J);
                        D1 = D1 + aLA[2][load][even] * S * POW(F5, J);
                        L = J + 1;
                        const auto odd = static_cast<std::size_t>(L);
                        U2 = U2 + aLA[1][load][odd] * S * POW(F5, J + 1);
                        D2 = D2 + aLA[2][load][odd] * S * POW(F5, J + 1);
                    }

                    J = aLP[load];
                    D = D1 * D1 + D2 * D2;
                    LI = (U2 * D1 - D2 * U1) / D;
                    LR = (U1 * D1 + U2 * D2) / D;
                }

                F2 = 1 / M;

                if (storage->connection(J, 1) == -storage->connection(J, 2) && K < 0)
                    F2 = 2 / M;

                IX1 = GETREF(J, J);
                matrix_real[IX1] = static_cast<float>(matrix_real[IX1] + (F2 * LI));
                matrix_imag[IX1] = static_cast<float>(matrix_imag[IX1] - (F2 * LR));
            }
        }

        /* REM ********** IMPEDANCE MATRIX FACTORIZATION **********    */
        /* REM ----- BEGIN MATRIX FACTOR TIME CALCULATION            */
    //    Print("BEGIN FACTOR MATRIX");
        Print("FACTOR MATRIX...");
        X=N;
        PCTN=X*(X-1)*(X+X-1);

        for( K = 1; K < N; K++ )
        {
            /* REM ----- SEARCH FOR PIVOT    */
            IX1 = GETREF(K,K);
            T=matrix_norm(IX1);
    //        T=GetAdd(REFDIM(aZR,IX1), REFDIM(aZI,IX1));
            I1=K;

            for( I = K+1; I <= N; I++ )
            {
                IX1 = GETREF(I,K);
                T1=matrix_norm(IX1);
    //            T1=GetAdd(REFDIM(aZR,IX1), REFDIM(aZI,IX1));

                if( T1 >= T )
                {
                    I1=I;
                    T=T1;
                }
            }

            /* REM ----- EXCHANGE ROWS K AND I1    */
            require_positive_pivot(T);

            if( I1 != K )
            {
                IX1 = GETREF(K,1);
                IX2 = GETREF(I1,1);

                for( J = 1; J <= N; J++ )
                {
                    T1=matrix_real[IX1];
                    T2=matrix_imag[IX1];
                    matrix_real[IX1]=matrix_real[IX2];
                    matrix_imag[IX1]=matrix_imag[IX2];
                    matrix_real[IX2]=static_cast<float>(T1);
                    matrix_imag[IX2]=static_cast<float>(T2);
                    IX1++; IX2++;
                }
            }

            pivot[static_cast<std::size_t>(K)]=I1;

            const auto upper_start = GETREF(K, K + 1);
            const float* const upper_real = matrix_real.data() + upper_start;
            const float* const upper_imag = matrix_imag.data() + upper_start;
            const int columns = N - K;

            /* REM ----- SUBTRACT ROW K FROM ROWS K+1 TO N    */
            for( I=K+1; I <= N; I++ )
            {
                /* REM ----- COMPUTE MULTIPLIER L(I,K)    */
                IX1 = GETREF(I,K);
                IX2 = GETREF(K,K);
                const double row_re = matrix_real[IX1];
                const double row_im = matrix_imag[IX1];
                const double pivot_re = matrix_real[IX2];
                const double pivot_im = matrix_imag[IX2];
                // Use the same rounded multiplier for elimination and substitution.
                matrix_real[IX1] = static_cast<float>((row_re * pivot_re + row_im * pivot_im) / T);
                matrix_imag[IX1] = static_cast<float>((row_im * pivot_re - row_re * pivot_im) / T);
                const double multiplier_re = matrix_real[IX1];
                const double multiplier_im = matrix_imag[IX1];
                const auto row_start = GETREF(I, K + 1);
                float* const row_real = matrix_real.data() + row_start;
                float* const row_imag = matrix_imag.data() + row_start;
                int column = 0;

#ifdef QMMANA_MININEC_SSE2
                // Update two independent columns with the legacy double operations,
                // rounding each result back to float before the next pivot.
                const auto load_pair = [](const float* values)
                {
                    return _mm_cvtps_pd(_mm_castsi128_ps(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(values))));
                };
                const auto store_pair = [](float* values, __m128d updated)
                {
                    _mm_storel_epi64(reinterpret_cast<__m128i*>(values), _mm_castps_si128(_mm_cvtpd_ps(updated)));
                };
                const __m128d re = _mm_set1_pd(multiplier_re);
                const __m128d im = _mm_set1_pd(multiplier_im);

                for (; column + 1 < columns; column += 2)
                {
                    const __m128d u_re = load_pair(upper_real + column);
                    const __m128d u_im = load_pair(upper_imag + column);
                    const __m128d delta_re = _mm_sub_pd(_mm_mul_pd(u_re, re), _mm_mul_pd(u_im, im));
                    const __m128d delta_im = _mm_add_pd(_mm_mul_pd(u_re, im), _mm_mul_pd(u_im, re));
                    store_pair(row_real + column, _mm_sub_pd(load_pair(row_real + column), delta_re));
                    store_pair(row_imag + column, _mm_sub_pd(load_pair(row_imag + column), delta_im));
                }
#endif
                for (; column < columns; ++column)
                {
                    const double upper_re = upper_real[column];
                    const double upper_im = upper_imag[column];
                    row_real[column] = static_cast<float>(row_real[column] - (upper_re * multiplier_re - upper_im * multiplier_im));
                    row_imag[column] = static_cast<float>(row_imag[column] - (upper_re * multiplier_im + upper_im * multiplier_re));
                }
            }

            X=N-K;
            PCT=1-X*(X-1)*(X+X-1)/PCTN;
        }

        /* REM ----- END MATRIX FACTOR TIME CALCULATION    */
    //    Print("FACTOR MATRIX: ");
    }

    if (solve_currents)
    {
        int excitation_exponent = 0;
        double excitation_peak = 0;

        for (std::size_t pulse = 1; pulse <= pulse_count; ++pulse)
        {
            current_real[pulse] = 0;
            current_imag[pulse] = 0;
        }

        for (std::size_t source = 1; source <= source_count; ++source)
        {
            const int pulse = feed_pulse[source];
            const auto slot = static_cast<std::size_t>(pulse);
            F2=1/M;

            if (storage->connection(pulse, 1) == -storage->connection(pulse, 2))
                F2=2/M;
            current_real[slot] = F2 * excitation_imag[source];
            current_imag[slot] = -F2 * excitation_real[source];
            excitation_peak = std::max({excitation_peak, std::abs(current_real[slot]), std::abs(current_imag[slot])});
        }

        // Rescale extreme excitations before entering the float solve. Leave headroom
        // for the matrix products and restore the physical current scale afterwards.
        if (std::isfinite(excitation_peak) && excitation_peak > 0 &&
            (excitation_peak < 0x1p-96 || excitation_peak > 0x1p96))
            excitation_exponent = std::ilogb(excitation_peak);

        for (std::size_t pulse = 1; pulse <= pulse_count; ++pulse)
        {
            current_real[pulse] = static_cast<float>(std::scalbn(current_real[pulse], -excitation_exponent));
            current_imag[pulse] = static_cast<float>(std::scalbn(current_imag[pulse], -excitation_exponent));
        }

        /* REM ----- PERMUTE EXCITATION    */
        for( K=1; K < N; K++ )
        {
            I1=pivot[static_cast<std::size_t>(K)];

            if( I1 != K )
            {
                T1=current_real[static_cast<std::size_t>(K)];
                T2=current_imag[static_cast<std::size_t>(K)];
                current_real[static_cast<std::size_t>(K)]=current_real[static_cast<std::size_t>(I1)];
                current_imag[static_cast<std::size_t>(K)]=current_imag[static_cast<std::size_t>(I1)];
                current_real[static_cast<std::size_t>(I1)]=T1;
                current_imag[static_cast<std::size_t>(I1)]=T2;
            }
        }

        /* REM ----- FORWARD ELIMINATION    */
        for( I=2; I <= N; I++ )
        {
            T1=0;
            T2=0;
            IX1 = GETREF(I,1);

            for( J=1; J < I; J++ )
            {
                T1=static_cast<float>(T1+(matrix_real[IX1]*current_real[static_cast<std::size_t>(J)]-matrix_imag[IX1]*current_imag[static_cast<std::size_t>(J)]));
                T2=static_cast<float>(T2+(matrix_real[IX1]*current_imag[static_cast<std::size_t>(J)]+matrix_imag[IX1]*current_real[static_cast<std::size_t>(J)]));
                IX1++;
            }

            current_real[static_cast<std::size_t>(I)]=static_cast<float>(current_real[static_cast<std::size_t>(I)]-T1);
            current_imag[static_cast<std::size_t>(I)]=static_cast<float>(current_imag[static_cast<std::size_t>(I)]-T2);
        }

        /* REM ----- BACK SUBSTITUTION        */
        for( I=N; I >= 1; I-- )
        {
            T1=0;
            T2=0;

            if( I != N )
            {
                IX1 = GETREF(I,I+1);

                for( J=I+1; J <= N; J++ )
                {
                    T1=static_cast<float>(T1+(matrix_real[IX1]*current_real[static_cast<std::size_t>(J)]-matrix_imag[IX1]*current_imag[static_cast<std::size_t>(J)]));
                    T2=static_cast<float>(T2+(matrix_real[IX1]*current_imag[static_cast<std::size_t>(J)]+matrix_imag[IX1]*current_real[static_cast<std::size_t>(J)]));
                    IX1++;
                }
            }

            IX1 = GETREF(I,I);
            T=matrix_norm(IX1);
    //        T=GetAdd(REFDIM(aZR,IX1), REFDIM(aZI,IX1));
            require_positive_pivot(T);
            T1=static_cast<float>(current_real[static_cast<std::size_t>(I)]-T1);
            T2=static_cast<float>(current_imag[static_cast<std::size_t>(I)]-T2);
            IX1 = GETREF(I,I);
            current_real[static_cast<std::size_t>(I)]=static_cast<float>((T1*matrix_real[IX1]+T2*matrix_imag[IX1])/T);
            current_imag[static_cast<std::size_t>(I)]=static_cast<float>((T2*matrix_real[IX1]-T1*matrix_imag[IX1])/T);
        }

        for (std::size_t pulse = 1; pulse <= pulse_count; ++pulse)
        {
            current_real[pulse] = std::scalbn(current_real[pulse], excitation_exponent);
            current_imag[pulse] = std::scalbn(current_imag[pulse], excitation_exponent);
            if (!std::isfinite(current_real[pulse]) || !std::isfinite(current_imag[pulse]))
                throw NumericalError("MININEC current is not finite");
        }

        FLG = 2;
    }

    Print("PULSE VOLTAGE[V]    CURRENT[mA]      IMPEDANCE(Ω)  SWR");
    PWR=0;
    supplied_power_w = 0;

    for (std::size_t source = 1; source <= source_count; ++source)
    {
        const auto pulse = static_cast<std::size_t>(feed_pulse[source]);
        CRd=current_real[pulse];
        CI=current_imag[pulse];
        T=CRd*CRd+CI*CI;
        require_positive_pivot(T);
        T1=(excitation_real[source]*CRd+excitation_imag[source]*CI)/T;
        T2=(excitation_imag[source]*CRd-excitation_real[source]*CI)/T;
        O2=(excitation_real[source]*CRd+excitation_imag[source]*CI)/2;
        PWR=PWR+O2;
        supplied_power_w += std::max(0.0, O2);
        float swr = static_cast<float>(CalcSWR(T1,T2,env.RO,env.JXO));
        Print("{} V=({:.6g},{:.6g}) I=({:.6g},{:.6g}) Z=({:.6g},{:.6g}) SWR={:.6g}",
              pAp->cdef[source - 1].PLUS,
              excitation_real[source], excitation_imag[source], CRd, CI, T1, T2, static_cast<double>(swr));

        if (source == 1)
        {
            RESL *rp = res.GetResP();
            rp->FQ = static_cast<float>(F);
            rp->R = static_cast<float>(T1);
            rp->JX = static_cast<float>(T2);
            rp->SWR = swr;
        }
    }

    if (!(PWR > 0.0) || !std::isfinite(PWR))
        throw NumericalError("MININEC accepted power is not positive and finite");
    if (!(supplied_power_w > 0.0) || !std::isfinite(supplied_power_w))
        throw NumericalError("MININEC supplied power is not positive and finite");
//    if( NS > 1 ) Print("TOTAL POWER = %lf[W]", PWR);
//    if( NS > 1 ) Print("TOTAL POWER                                      %lf", PWR);
//    getch();
}

void MininecCalculation::S497(void)
{
    res.ClearCur();

    S196();
    Print("CURRENT DATA...");

    for (K = 1; K <= NW; K++)
    {
        const auto wire_index = static_cast<std::size_t>(K);
        const auto& pulses = aN[wire_index];
        const int grounded_end = aJ1[wire_index];
        const bool grounded_start = G != 1 && grounded_end == -1;
        N1 = pulses[1];
        N2 = pulses[2];
        I = N1;
        C = storage->connection(I, 1);

        if (N1 == 0 && N2 == 0)
            C = K;

        if (grounded_start)
        {
            if (N1 > N2)
                N2 = N1;
        }
        else
        {
            Ei = 1;
            S572();
            I2f = I1f;
            J2f = J1f;
            S607();
            res.SetCur(pAp, wire_index - 1, I1f, J1f, S1);
        }

        if (grounded_start || N1 != 0)
        {
            if (!grounded_start && C != K && Ic == 'J')
                N1 = N1 + 1;

            for (I = N1; I < N2; I++)
            {
                I2f = storage->cr[static_cast<std::size_t>(I)];
                J2f = storage->ci[static_cast<std::size_t>(I)];
                S607();

                if (I > 0)
                    res.SetCur(static_cast<std::size_t>(I - 1), I2f, J2f, S1);
            }
        }

        I = N2;
        C = storage->connection(I, 2);
        const bool has_pulses = N1 != 0 || N2 != 0;

        if (!has_pulses)
            C = K;

        bool use_last_pulse = G != 1 && grounded_end == 1;

        if (!use_last_pulse)
        {
            Ei = 2;
            S572();
            use_last_pulse = has_pulses && N1 <= N2 && (C == K || Ic != 'J');
        }

        if (use_last_pulse)
        {
            I2f = storage->cr[static_cast<std::size_t>(N2)];
            J2f = storage->ci[static_cast<std::size_t>(N2)];
            S607();

            if (N2 > 0)
                res.SetCur(static_cast<std::size_t>(N2 - 1), I2f, J2f, S1);

            if (grounded_end == 1)
                continue;
        }

        I2f = I1f;
        J2f = J1f;
        S607();
    }

    res.FinishCur();
}

void MininecCalculation::S572(void)
{
    Ic = 'E';
    I1f = 0;
    J1f = 0;

    if (C != K && C != 0)
    {
        Ic = 'J';
        I1f = storage->cr[static_cast<std::size_t>(I)];
        J1f = storage->ci[static_cast<std::size_t>(I)];
    }

    const auto wire_count = static_cast<std::size_t>(NW);
    const auto current_wire = static_cast<std::size_t>(K);

    for (std::size_t wire_index = 1; wire_index <= wire_count; ++wire_index)
    {
        if (wire_index == current_wire)
            continue;

        const auto& pulses = aN[wire_index];
        L1 = pulses[1];
        L2 = pulses[2];

        if (Ei == 2)
        {
            CO = storage->connection(L2, 2);
            CT = storage->connection(L1, 1);
            L3 = L2;
            L4 = L1;
        }
        else
        {
            CO = storage->connection(L1, 1);
            CT = storage->connection(L2, 2);
            L3 = L1;
            L4 = L2;
        }

        if (CO == -K)
        {
            I1f = I1f - storage->cr[static_cast<std::size_t>(L3)];
            J1f = J1f - storage->ci[static_cast<std::size_t>(L3)];
            Ic = 'J';
        }

        if (CT == K)
        {
            I1f = I1f + storage->cr[static_cast<std::size_t>(L4)];
            J1f = J1f + storage->ci[static_cast<std::size_t>(L4)];
            Ic = 'J';
        }
    }
}

void MininecCalculation::S607(void)
{
/*
    REM ----- CALCULATE S1 AND S2
*/
    I3f=I2f*I2f;
    J3f=J2f*J2f;

    if (I3f > 0 || J3f > 0)
        S1 = sqrt(I3f + J3f);
    else
        S1 = 0.0;

    if( I2f!=0 )
    {
        S2=atan(J2f/I2f)/P0;

        if( I2f > 0 )
            return;

        S2=S2+SGN(J2f)*180;
    }
    else
    {
        S2=0.0;
    }
}

void MininecCalculation::S621(void)
{
    if (FLG < 2)
        S196();

    O2 = PWR;

    if (NM != 0)
    {
        for (I = 1; I <= NM; I++)
        {
            const auto medium = static_cast<std::size_t>(I);
            Z6 = aT[medium];
            Z7 = -aV[medium] / (2 * P * F * 8.85E-06);
            S184();
            D = W6 * W6 + W7 * W7;
            aZ1[medium] = W6 / D;
            aZ2[medium] = -W7 / D;
        }
    }

    if (NZ == 0)
        NZ = 1;

    if (NA == 0)
        NA = 1;

    require_field_grid({NZ, NA});
    // MMANA-GAL Basic normalizes gain to power supplied without energy recovery.
    K9f = .016678 / supplied_power_w;
    Q1 = AA;

    for (I1 = 1; I1 <= NA; I1++)
    {
        U3 = Q1 * P0;
        V1 = -sin(U3);
        V2 = cos(U3);
        Q2 = ZA;

        for (I2 = 1; I2 <= NZ; I2++)
        {
            U4 = Q2 * P0;
            R3 = cos(U4);
            T3 = -sin(U4);
            T1 = R3 * V2;
            T2 = -R3 * V1;
            R1 = -T3 * V2;
            R2 = T3 * V1;
            X1 = 0;
            Y1 = 0;
            Z1 = 0;
            X2 = 0;
            Y2 = 0;
            Z2 = 0;

            for (K = 1; K >= G; K -= 2)
            {
                const bool real_reflection = K < 0 && NM != 0;

                for (I = 1; I <= N; I++)
                {
                    const bool grounded = storage->connection(I, 1) == -storage->connection(I, 2);

                    if (K <= 0 && grounded)
                        continue;

                    const auto pulse = static_cast<std::size_t>(I);
                    J = 2 * storage->wi[pulse] - 1 + I;
                    const auto position = static_cast<std::size_t>(J);

                    double phase;

                    if (real_reflection)
                    {
                        // Find the specular point for the real-ground reflection.
                        T4 = 100000;

                        if (R3 != 0)
                            T4 = -storage->z[position] * T3 / R3;

                        B9 = T4 * V2 + storage->x[position];

                        if (TB != 1)
                        {
                            B9 = B9 * B9 + POW(storage->y[position] - T4 * V1, 2);

                            if (B9 > 0)
                                B9 = sqrt(B9);
                        }

                        J2 = NM;

                        for (J1 = NM; J1 >= 1; J1--)
                        {
                            if (B9 <= aU[static_cast<std::size_t>(J1)])
                                J2 = J1;
                        }

                        const auto medium = static_cast<std::size_t>(J2);
                        Z4 = aZ1[medium];
                        Z5 = aZ2[medium];

                        // Include the ground screen impedance in parallel.
                        if (NR != 0 && !(B9 > aU[1]))
                        {
                            R = B9 + NR * RR;
                            Z8 = W * R * log(R / (NR * RR)) / NR;
                            S8 = -Z5 * Z8;
                            S9 = Z4 * Z8;
                            T8 = Z4;
                            T9 = Z5 + Z8;
                            D = T8 * T8 + T9 * T9;
                            Z4 = (S8 * T8 + S9 * T9) / D;
                            Z5 = (S9 * T8 - S8 * T9) / D;
                        }

                        Z6 = 1 - (Z4 * Z4 - Z5 * Z5) * T3 * T3;
                        Z7 = -(2 * Z4 * Z5) * T3 * T3;
                        S184();

                        // Vertical reflection coefficient.
                        S8 = R3 - (W6 * Z4 - W7 * Z5);
                        S9 = -(W6 * Z5 + W7 * Z4);
                        T8 = R3 + (W6 * Z4 - W7 * Z5);
                        T9 = W6 * Z5 + W7 * Z4;
                        D = T8 * T8 + T9 * T9;
                        V8 = (S8 * T8 + S9 * T9) / D;
                        V9 = (S9 * T8 - S8 * T9) / D;

                        // Horizontal reflection coefficient.
                        S8 = W6 - R3 * Z4;
                        S9 = W7 - R3 * Z5;
                        T8 = W6 + R3 * Z4;
                        T9 = W7 + R3 * Z5;
                        D = T8 * T8 + T9 * T9;
                        H8 = (S8 * T8 + S9 * T9) / D - V8;
                        H9 = (S9 * T8 - S8 * T9) / D - V9;

                        phase = W * (storage->x[position] * R1 + storage->y[position] * R2 -
                                     (storage->z[position] - 2 * aH[medium]) * R3);
                    }
                    else
                    {
                        phase = W * (storage->x[position] * R1 + storage->y[position] * R2 +
                                     storage->z[position] * K * R3);
                    }

                    // Both ends share the pulse position, phase and reflection data.
                    const double phase_cos = cos(phase);
                    const double phase_sin = sin(phase);
                    const double pulse_real = storage->cr[pulse];
                    const double pulse_imag = storage->ci[pulse];
                    const double rotated_real = phase_cos * pulse_real - phase_sin * pulse_imag;
                    const double rotated_imag = phase_cos * pulse_imag + phase_sin * pulse_real;

                    for (int end = 1; end <= 2; ++end)
                    {
                        const int connection = storage->connection(I, end);
                        const auto wire = static_cast<std::size_t>(ABS(connection));
                        F3 = SGN(connection) * W * aS[wire] / 2;

                        if (grounded && F3 < 0)
                            continue;

                        B1 = F3 * rotated_real;
                        B2 = F3 * rotated_imag;

                        if (!real_reflection)
                        {
                            if (grounded)
                            {
                                Z1 = Z1 + 2 * B1 * aCG[wire];
                                Z2 = Z2 + 2 * B2 * aCG[wire];
                            }
                            else
                            {
                                X1 = X1 + K * B1 * aCA[wire];
                                X2 = X2 + K * B2 * aCA[wire];
                                Y1 = Y1 + K * B1 * aCB[wire];
                                Y2 = Y2 + K * B2 * aCB[wire];
                                Z1 = Z1 + B1 * aCG[wire];
                                Z2 = Z2 + B2 * aCG[wire];
                            }

                            continue;
                        }

                        W6 = B1 * V8 - B2 * V9;
                        W7 = B1 * V9 + B2 * V8;
                        D = aCA[wire] * V1 + aCB[wire] * V2;
                        Z6 = D * (B1 * H8 - B2 * H9);
                        Z7 = D * (B1 * H9 + B2 * H8);
                        X1 = X1 - (aCA[wire] * W6 + V1 * Z6);
                        X2 = X2 - (aCA[wire] * W7 + V1 * Z7);
                        Y1 = Y1 - (aCB[wire] * W6 + V2 * Z6);
                        Y2 = Y2 - (aCB[wire] * W7 + V2 * Z7);
                        Z1 = Z1 + aCG[wire] * W6;
                        Z2 = Z2 + aCG[wire] * W7;
                    }
                }
            }

            H2 = -(X1 * T1 + Y1 * T2 + Z1 * T3) * G0;
            H1 = (X2 * T1 + Y2 * T2 + Z2 * T3) * G0;
            X4 = -(X1 * V1 + Y1 * V2) * G0;
            X3 = (X2 * V1 + Y2 * V2) * G0;

            P1 = -999;
            P2 = P1;
            P3 = P1;
            T1 = K9f * (H1 * H1 + H2 * H2);
            T2 = K9f * (X3 * X3 + X4 * X4);
            T3 = T1 + T2;

            if (T1 > 1E-30)
                P1 = 4.343 * log(T1);

            if (T2 > 1E-30)
                P2 = 4.343 * log(T2);

            if (T3 > 1E-30)
                P3 = 4.343 * log(T3);

            if (far_samples)
                far_samples->push_back({Q2, Q1, P1, P2, P3});
            else
                res.SetPtn(P1, P2, P3);

            Q2 = Q2 + ZC;
        }

        Q1 = Q1 + AC;
    }
}

std::array<std::complex<double>, 3> MininecCalculation::S875(
    bool magnetic, double x_m, double y_m, double z_m, double power_w)
{
    std::array<std::complex<double>, 3> sample{};
    FVS = -1;
    O2 = power_w;
    F1 = sqrt(O2 / PWR);

    if (magnetic)
        F1 = F1 / S0 / 4 / P;
    else
        storage->electric_field_integrals.resize(static_cast<std::size_t>(N) + 1);

    // Preserve the coordinate arithmetic of a one-point grid with zero steps.
    ZZ = z_m + 0.0;
    YY = y_m + 0.0;
    XX = x_m + 0.0;

    A1 = 0;
    A3 = 0;
    A4 = 0;

    const auto accumulate_potential = [this, magnetic]()
    {
        const bool compute_integrals = magnetic || I == 1;
        const bool save_integrals = !magnetic && I == 1;

        for (J = 1; J <= N; J++)
        {
            const int first_connection = storage->connection(J, 1);
            const int last_connection = storage->connection(J, 2);
            J1 = ABS(first_connection);
            J2 = ABS(last_connection);
            J3 = J2;

            if (J1 > J2)
                J3 = J1;

            F4 = SGN(first_connection);
            F5 = SGN(last_connection);
            F6 = 1;
            F7 = 1;
            U5 = 0;
            U6 = 0;

            const auto pulse = static_cast<std::size_t>(J);
            const auto first_wire = static_cast<std::size_t>(J1);
            const auto last_wire = static_cast<std::size_t>(J2);

            for (K = 1; K >= G; K -= 2)
            {
                if (first_connection == -last_connection)
                {
                    if (K < 0)
                        continue;

                    F6 = F4;
                    F7 = F5;
                }

                P1 = 0;
                const double position = 2 * J3 + J - 1;
                const auto image = static_cast<std::size_t>(K < 0);

                if (compute_integrals)
                {
                    P2 = position;
                    P3 = P2 + .5;
                    P4i = J2;
                    S75();
                    U1 = T1 * F5;
                    U2 = T2 * F5;
                }

                P3 = position;
                P2 = P3 - .5;
                P4i = J1;

                if (compute_integrals)
                {
                    S66();
                    V1 = F4 * T1;
                    V2 = F4 * T2;

                    if (save_integrals)
                        storage->electric_field_integrals[pulse][image] = {U1, U2, V1, V2};
                }
                else
                {
                    // The undisplaced electric-field integrals are shared by all three axes.
                    const auto& integrals = storage->electric_field_integrals[pulse][image];
                    U1 = integrals.last_real;
                    U2 = integrals.last_imag;
                    V1 = integrals.first_real;
                    V2 = integrals.first_imag;
                }

                X3 = U1 * aCA[last_wire] + V1 * aCA[first_wire];
                Y3 = U1 * aCB[last_wire] + V1 * aCB[first_wire];
                Z3 = (F7 * U1 * aCG[last_wire] + F6 * V1 * aCG[first_wire]) * K;
                X5 = U2 * aCA[last_wire] + V2 * aCA[first_wire];
                Y5 = U2 * aCB[last_wire] + V2 * aCB[first_wire];
                Z5 = (F7 * U2 * aCG[last_wire] + F6 * V2 * aCG[first_wire]) * K;

                if (magnetic)
                {
                    const auto slot = static_cast<std::size_t>(J9);
                    const double real = storage->cr[pulse];
                    const double imaginary = storage->ci[pulse];
                    aKf[1][slot] = aKf[1][slot] + (X3 * real - X5 * imaginary) * K;
                    aKf[2][slot] = aKf[2][slot] + (X5 * real + X3 * imaginary) * K;
                    aKf[3][slot] = aKf[3][slot] + (Y3 * real - Y5 * imaginary) * K;
                    aKf[4][slot] = aKf[4][slot] + (Y5 * real + Y3 * imaginary) * K;
                    aKf[5][slot] = aKf[5][slot] + (Z3 * real - Z5 * imaginary) * K;
                    aKf[6][slot] = aKf[6][slot] + (Z5 * real + Z3 * imaginary) * K;
                    continue;
                }

                D1 = (X3 * T5 + Y3 * T6 + Z3 * T7) * W2;
                D2 = (X5 * T5 + Y5 * T6 + Z5 * T7) * W2;

                P1 = .5;
                P2 = P3;
                P3 = P3 + 1;
                P4i = J2;
                S56();
                U1 = T1;
                U2 = T2;

                P1 = -P1;
                S56();
                U1 = (T1 - U1) / aS[last_wire];
                U2 = (T2 - U2) / aS[last_wire];

                P1 = -P1;
                P3 = P2;
                P2 = P2 - 1;
                P4i = J1;
                S56();
                U3 = T1;
                U4 = T2;

                P1 = -P1;
                S56();

                // Gradient of the scalar potential.
                U5 = (U1 + (U3 - T1) / aS[first_wire] + D1) * K + U5;
                U6 = (U2 + (U4 - T2) / aS[first_wire] + D2) * K + U6;
            }

            if (!magnetic)
            {
                const double real = storage->cr[pulse];
                const double imaginary = storage->ci[pulse];
                U7 = U5 * real - U6 * imaginary + U7;
                U8 = U6 * real + U5 * imaginary + U8;
            }
        }
    };

    for (I = 1; I <= 3; I++)
    {
        X0 = XX;
        Y0 = YY;
        Z0 = ZZ;

        if (magnetic)
        {
            for (std::size_t row = 1; row < aKf.size(); ++row)
            {
                aKf[row][1] = 0;
                aKf[row][2] = 0;
            }

            // Sample the vector potential on both sides of the point along this axis.
            J8 = -1;

            for (J9 = 1; J9 <= 2; J9++)
            {
                switch (I)
                {
                    case 1:
                        X0 = XX + J8 * S0 / 2;
                        break;
                    case 2:
                        Y0 = YY + J8 * S0 / 2;
                        break;
                    case 3:
                        Z0 = ZZ + J8 * S0 / 2;
                        break;
                }

                accumulate_potential();
                J8 = 1;
            }

            switch (I)
            {
                case 1:
                    aH[3] = aKf[5][1] - aKf[5][2];
                    aH[4] = aKf[6][1] - aKf[6][2];
                    aH[5] = aKf[3][2] - aKf[3][1];
                    aH[6] = aKf[4][2] - aKf[4][1];
                    break;
                case 2:
                    aH[1] = aKf[5][2] - aKf[5][1];
                    aH[2] = aKf[6][2] - aKf[6][1];
                    aH[5] = aH[5] - aKf[1][2] + aKf[1][1];
                    aH[6] = aH[6] - aKf[2][2] + aKf[2][1];
                    break;
                case 3:
                    aH[1] = aH[1] - aKf[3][2] + aKf[3][1];
                    aH[2] = aH[2] - aKf[4][2] + aKf[4][1];
                    aH[3] = aH[3] + aKf[1][2] - aKf[1][1];
                    aH[4] = aH[4] + aKf[2][2] - aKf[2][1];
                    break;
            }

            continue;
        }

        T5 = 0;
        T6 = 0;
        T7 = 0;

        switch (I)
        {
            case 1:
                T5 = 2 * S0;
                break;
            case 2:
                T6 = 2 * S0;
                break;
            case 3:
                T7 = 2 * S0;
                break;
        }

        U7 = 0;
        U8 = 0;
        accumulate_potential();

        U7 = -M * U7 / S0;
        U8 = M * U8 / S0;
        S1 = 0;

        if (U7 || U8)
            S1 = sqrt(U7 * U7 + U8 * U8);

        S2 = 0;

        if (U8 != 0)
            S2 = atan(U7 / U8) / P0;

        if (!(U8 > 0))
            S2 = S2 + SGN(U7) * 180;

        sample[static_cast<std::size_t>(I - 1)] = {F1 * U8 * IVSQ2, F1 * U7 * IVSQ2};

        S1 = S1 * S1;
        S2 = S2 * P0;
        A1 = A1 + S1 * cos(2 * S2);
        A3 = A3 + S1 * sin(2 * S2);
        A4 = A4 + S1;
    }

    if (magnetic)
    {
        for (std::size_t component = 0; component < sample.size(); ++component)
        {
            const auto slot = 2 * component + 1;
            const double real = aH[slot];
            const double imaginary = aH[slot + 1];
            S1 = 0;

            if (real || imaginary)
                S1 = sqrt(real * real + imaginary * imaginary);

            S2 = 0;

            if (real != 0)
                S2 = atan(imaginary / real) / P0;

            if (real <= 0)
                S2 = S2 + SGN(imaginary) * 180;

            sample[component] = {F1 * real * IVSQ2, F1 * imaginary * IVSQ2};

            S1 = S1 * S1;
            S2 = S2 * P0;
            A1 = A1 + S1 * cos(2 * S2);
            A3 = A3 + S1 * sin(2 * S2);
            A4 = A4 + S1;
        }
    }

    PK = sqrt(A4 / 2 + sqrt(A1 * A1 + A3 * A3) / 2);
    return sample;
}

void MininecCalculation::S1299(void)
{
    const auto wire = static_cast<std::size_t>(I);
    const auto last_endpoint = static_cast<std::size_t>(I + NW);
    storage->ef[wire] = X1;
    storage->l[wire] = Y1;
    storage->m[wire] = Z1;
    storage->ef[last_endpoint] = X2;
    storage->l[last_endpoint] = Y2;
    storage->m[last_endpoint] = Z2;
    Gi = 0;
    I1 = 0;
    I2 = 0;
    aJ1[wire] = 0;
    aJ2[wire][1] = -I;
    aJ2[wire][2] = -I;

    const bool grounded_start = G != 1 && Z1 == 0;

    if (grounded_start)
    {
        I1 = -I;
        aJ1[wire] = -1;
    }
    else if (G != 1 && Z2 == 0)
    {
        I2 = -I;
        aJ1[wire] = 1;
        Gi = 1;
    }

    if (I == 1)
        return;

    const auto matches = [this](std::size_t endpoint, double x, double y, double z)
    {
        return x == storage->ef[endpoint] && y == storage->l[endpoint] && z == storage->m[endpoint];
    };

    if (!grounded_start)
    {
        for (J = 1; J < I; J++)
        {
            const auto previous_wire = static_cast<std::size_t>(J);
            const auto previous_end = static_cast<std::size_t>(J + NW);

            if (matches(previous_wire, X1, Y1, Z1))
            {
                I1 = -J;
                aJ2[wire][1] = J;

                if (aJ2[previous_wire][1] == -J)
                    aJ2[previous_wire][1] = J;

                break;
            }

            if (matches(previous_end, X1, Y1, Z1))
            {
                I1 = J;
                aJ2[wire][1] = J;

                if (aJ2[previous_wire][2] == -J)
                    aJ2[previous_wire][2] = J;

                break;
            }
        }
    }

    if (Gi == 1)
        return;

    for (J = 1; J < I; J++)
    {
        const auto previous_wire = static_cast<std::size_t>(J);
        const auto previous_end = static_cast<std::size_t>(J + NW);

        if (matches(previous_end, X2, Y2, Z2))
        {
            I2 = -J;
            aJ2[wire][2] = J;

            if (aJ2[previous_wire][2] == -J)
                aJ2[previous_wire][2] = J;

            break;
        }

        if (matches(previous_wire, X2, Y2, Z2))
        {
            I2 = J;
            aJ2[wire][2] = J;

            if (aJ2[previous_wire][1] == -J)
                aJ2[previous_wire][1] = J;

            break;
        }
    }
}


/************************************************************************

************************************************************************/
int MininecCalculation::InitAntData(ANTDEF *ap)
{
    if (!storage || !ap || env.pmax < 1 || static_cast<std::size_t>(env.pmax) > storage->capacity)
        throw GeometryError("MININEC storage is not initialized for the requested limit");

    if (ap->wmax < 0 || ap->wmax > WMAX || ap->lmax < 0 || ap->lmax > LMAX ||
        ap->cmax < 1 || ap->cmax > CMAX || env.mmax < 0 || env.mmax > EMAX)
        throw GeometryError("MININEC input storage limit exceeded");

    if (env.type == 2 && env.mmax < 1)
        throw GeometryError("Real ground requires at least one medium");
    pAp = ap;
    MW=WZMAX;
    /*REM ----- MAXIMUM NUMBER OF LOADS = 11*/
    ML=LMAX;
    /*REM ----- MAXIMUM ORDER OF S-DOMAIN LOADS = 8*/
    MA=SMAX;
    /*REM ----- MAXIMUM NUMBER OF MEDIA = 6*/
    MM=EMAX;
    /*REM ----- H MUST BE DIMENSIONED AT LEAST 6*/
    /*REM ----- MAXIMUM NUMBER OF PULSES = 50 */
    MP=env.pmax;

    static constexpr std::array<double, 15> quadrature_coefficients{
        0,
        .288675135,.5,.430568156,.173927423,.169990522,.326072577,
        .480144928,.050614268,.398333239,.111190517,
        .262766205,.156853323,.091717321,.181341892
    };
    int    i;

    P=4*atan(1);
    /*REM ----- CHANGES DEGREES TO RADIANS*/
    P0=P/180;
    /*REM ----- INTRINSIC IMPEDANCE OF FREE SPACE DIVIDED BY 2 PI*/
    G0=29.979221;

    /*REM ---------- Q-VECTOR FOR GAUSSIAN QUADRATURE*/
    aQ = quadrature_coefficients;

    /*REM ---------- E-VECTOR FOR COEFFICIENTS OF ELLIPTIC INTEGRAL*/
    C0 = 1.38629436112;
    C1 = 0.09666344259;
    C2 = 0.03590092383;
    C3 = 0.03742563713;
    C4 = 0.01451196212;
    C5 = 0.5;
    C6 = 0.12498593397;
    C7 = 0.06880248576;
    C8 = 0.0332835346;
    C9 = 0.00441787012;

    // Set the frequency
    if( ap->cfq == 0.0 )
        ap->cfq = ap->fq;

    F = ap->cfq;

    if( F==0 )
        F=299.8;
    W=light_speed_m_mhz/F;
    /* REM -----VIRTUAL DIPOLE LENGTH FOR NEAR FIELD CALCULATION    */
    S0=0.001*W;
    /* REM ----- 1 / (4 * PI * OMEGA * EPSILON)    */
    M=4.77783352*W;
    /* REM ----- SET SMALL RADIUS MODIFICATION CONDITION    */
    SRM=0.0001*W;
    Print("WAVE LENGTH = {:.6f}[m]", W);
    // RMD also supplies the legacy composite-wire subdivision threshold.
    ap->RMD = 299.8/F;
    /* REM ----- 2 PI / WAVELENGTH    */
    W=2*P/W;
    W2=W*W/2;
    FLG=0;

if (!SetWZ(ap, exeenv.log))
    throw GeometryError("Cannot prepare MININEC geometry");
    // Configure the ground model
    NR=0;

    if( env.type )
    {        // Perfect ground by default
        G = -1;
        NM = 0;
        TB = 1;

        if( env.type == 2 )
        {    // Real ground
            NM = env.mmax;
            const auto medium_count = static_cast<std::size_t>(env.mmax);

            for (std::size_t medium = 0; medium < medium_count; ++medium)
            {
                const auto slot = medium + 1;
                aT[slot] = env.rel[medium];
                aV[slot] = env.cond[medium];
                aU[slot] = (env.intval[medium] == NULLV) ? 1000000.0 : env.intval[medium];
                aH[slot] = (env.height[medium] == NULLV) ? 0 : env.height[medium];
            }

            if( env.mtype )
            {    // Ground screen
                NR = env.gscrcnt;
                RR = env.gscrr;
                TB = 2;
            }
            else
            {
                NR = 0;
            }

            // The last ground medium extends beyond the modeled boundaries.
            if (aU[medium_count] < 1000000.0)
                aU[medium_count] = 1000000.0;
        }
    }
    else
    {
        G = 1;
        NM = 0;
    }


    // Set up the wires
    NW = ap->wzmax;        // Number of wires
    N=0;
    HeightOff = (env.type ? env.antheight : 0.0);

    for( I = 1; I <= NW; I++ )
    {
        const auto& wire = ap->wzdef[static_cast<std::size_t>(I - 1)];
        S1 = wire.SEG;

        // Two free ends can reduce the pulse count; check the actual N below
        // after connectivity rather than rejecting a valid SEG=MP+1 wire.
        if (S1 < 1 || S1 > MP + 2)
            throw GeometryError("Invalid expanded segment count");
        X1 = wire.X1;
        Y1 = wire.Y1;
        Z1 = wire.Z1 + HeightOff;
        X2 = wire.X2;
        Y2 = wire.Y2;
        Z2 = wire.Z2 + HeightOff;
        aA[static_cast<std::size_t>(I)] = wire.R;

        if( (X1==X2) && (Y1==Y2) && (Z1==Z2) )
        {
            Print("ZERO LENGTH WIRE. (No.{})", I);
            return 0;
        }

        S1299();        // Connection
        X3=X2-X1;
        Y3=Y2-Y1;
        Z3=Z2-Z1;
        D=std::sqrt(squared_length(X3,Y3,Z3));
        aCA[static_cast<std::size_t>(I)]=X3/D;
        aCB[static_cast<std::size_t>(I)]=Y3/D;
        aCG[static_cast<std::size_t>(I)]=Z3/D;
        aS[static_cast<std::size_t>(I)]=D/S1;
        /*REM ----- COMPUTE CONNECTIVITY DATA (PULSES N1 TO N)    */
        N1=N+1;
        aN[static_cast<std::size_t>(I)][1]=N1;

        if( (S1==1) && (I1==0) )
            aN[static_cast<std::size_t>(I)][1]=0;
        N=static_cast<int>(N1+S1);

        if( I1==0 )
            N=N-1;

        if( I2==0 )
            N=N-1;

        if( N > MP )
        {
            Print("PULSE NUMBER EXCEEDS DIMENSION (MAX={})", env.pmax);
            return 0;
        }

        aN[static_cast<std::size_t>(I)][2]=N;

        if( (S1==1) && (I2==0) )
            aN[static_cast<std::size_t>(I)][2]=0;

        if (N < N1)
        {
            // A single segment with two free ends has no pulse.
            I1 = N1 + 2 * (I - 1);
            storage->x[static_cast<std::size_t>(I1)] = X1;
            storage->y[static_cast<std::size_t>(I1)] = Y1;
            storage->z[static_cast<std::size_t>(I1)] = Z1;
            I1 = I1 + 1;
            storage->x[static_cast<std::size_t>(I1)] = X2;
            storage->y[static_cast<std::size_t>(I1)] = Y2;
            storage->z[static_cast<std::size_t>(I1)] = Z2;
            continue;
        }

        for (J = N1; J <= N; J++)
        {
            storage->connection(J, 1) = I;
            storage->connection(J, 2) = I;
            storage->wi[static_cast<std::size_t>(J)] = I;
        }

        storage->connection(N1, 1) = I1;
        storage->connection(N, 2) = I2;

        // Compute the coordinates at the segment boundaries.
        I1 = N1 + 2 * (I - 1);
        I3 = I1;
        const auto start = static_cast<std::size_t>(I1);
        storage->x[start] = X1;
        storage->y[start] = Y1;
        storage->z[start] = Z1;

        const int first_connection = storage->connection(N1, 1);

        if (first_connection != 0)
        {
            I2 = ABS(first_connection);
            const auto connected_wire = static_cast<std::size_t>(I2);
            F3 = SGN(first_connection) * aS[connected_wire];
            storage->x[start] = std::fma(-F3, aCA[connected_wire], storage->x[start]);
            storage->y[start] = std::fma(-F3, aCB[connected_wire], storage->y[start]);

            if (first_connection == -I)
                F3 = -F3;

            storage->z[start] = std::fma(-F3, aCG[connected_wire], storage->z[start]);
            I3 = I3 + 1;
        }

        I6 = N + 2 * I;

        for (I4 = I1 + 1; I4 <= I6; I4++)
        {
            J = I4 - I3;
            const auto boundary = static_cast<std::size_t>(I4);
            storage->x[boundary] = advance_coordinate(X1, X3, J, 1.0, S1);
            storage->y[boundary] = advance_coordinate(Y1, Y3, J, 1.0, S1);
            storage->z[boundary] = advance_coordinate(Z1, Z3, J, 1.0, S1);
        }

        const int last_connection = storage->connection(N, 2);

        if (last_connection != 0)
        {
            I2 = ABS(last_connection);
            const auto connected_wire = static_cast<std::size_t>(I2);
            F3 = SGN(last_connection) * aS[connected_wire];
            I3 = I6 - 1;
            const auto end = static_cast<std::size_t>(I6);
            const auto previous = static_cast<std::size_t>(I3);
            storage->x[end] = std::fma(F3, aCA[connected_wire], storage->x[previous]);
            storage->y[end] = std::fma(F3, aCB[connected_wire], storage->y[previous]);

            if (I == -last_connection)
                F3 = -F3;

            storage->z[end] = std::fma(F3, aCG[connected_wire], storage->z[previous]);
        }
    }

    if (N <= 0)
    {
        Print("NUMBER OF PULSES IS ZERO....");
        return 0;
    }

    const auto has_no_pulses = [this](int wire)
    {
        const auto& endpoints = aN[static_cast<std::size_t>(wire)];
        return endpoints[1] == 0 && endpoints[2] == 0;
    };

    const auto find_wire_with_pulses = [this, &has_no_pulses]()
    {
        for (; K <= NW; K++)
        {
            J = K;

            if (!has_no_pulses(K))
                return true;
        }

        return false;
    };

    K = 1;
    J = 0;

    for (I = 1; I <= N; I++)
    {
        const auto pulse = static_cast<std::size_t>(I);
        I1 = 2 * storage->wi[pulse] - 1 + I;

        if (K <= NW && K != J && !find_wire_with_pulses())
            continue;

        bool scan_again;

        do
        {
            i = K - 1;
            auto& wire = ap->wzdef[static_cast<std::size_t>(i)];

            if (!wire.PNo)
                wire.PNo = I;

            if (!wire.SNo)
                wire.SNo = I1;

            wire.SMax = I1;

            const auto& endpoints = aN[static_cast<std::size_t>(K)];

            if (I == endpoints[2] || endpoints[1] == endpoints[2] || storage->connection(I, 2) == 0)
                K = K + 1;

            if (storage->connection(I, 1) == 0)
                storage->connection(I, 1) = storage->wi[pulse];

            if (storage->connection(I, 2) == 0)
                storage->connection(I, 2) = storage->wi[pulse];

            // A trailing wire search runs before advancing the current pulse.
            scan_again = (K == NW && has_no_pulses(K)) || (I == N && K < NW);
        } while (scan_again && find_wire_with_pulses());
    }

    pmax = static_cast<unsigned int>(N);
    Print("TOTAL PULSE = {}", N);
    /*:L1291*/
    /*REM ----- EXCITATION INPUT*/
    /*:L1288*/
    /*REM ----- LOADS/NETWORKS INPUT*/
    FLG=0;

    AdjPlusNo(ap);        // Adjust the pulse numbers

// Set up the loads

    NL = ap->lenb ? ap->lmax : 0;

    for( I=1; I <= NL; I++ )
    {
        const auto slot = static_cast<std::size_t>(I);
        const auto& load = ap->ldef[slot - 1];
        aLS[slot] = 0;
        aLP[slot] = load.PLUSNo;

        if( aLP[slot] <= 0 || aLP[slot] > N )
        {
            Print( "PULSE NUMBER EXCEEDS NUMBER OF PULSES..." );
            return 0;
        }

        switch(load.TYPE)
        {
            case 0:        // LC
                if( load.A[0] && load.B[0] )
                {        // Parallel resonant circuit
                    CalcParaZ(aLA[1][slot][1], aLA[2][slot][1], ap->cfq, load.A[0], load.B[0], load.A[1]);
                }
                else if( load.A[0] )
                {        // L
                    aLA[2][slot][1] = ap->cfq*PAI2*load.A[0];                    // jwl

                    if( load.A[1] )
                    {
                        aLA[1][slot][1] = aLA[2][slot][1]/load.A[1];
                    }
                    else
                    {    // Q=0
                        aLA[1][slot][1] = 0;
                    }
                }
                else
                {                                // C
                    aLA[2][slot][1] = -1.0/(ap->cfq*PAI2*load.B[0]*1.0e-6);    // 1/jwc

                    if( load.A[1] )
                    {
                        aLA[1][slot][1] = -(aLA[2][slot][1]/load.A[1]);
                    }
                    else
                    {    // Q=0
                        aLA[1][slot][1] = 0;
                    }
                }

                break;
            case 1:       // R+jX
                aLA[1][slot][1] = load.A[0];
                aLA[2][slot][1] = load.B[0];
                break;
            case 2:        // S-DOMAIN
            {
                aLS[slot] = load.SN;        // Set the S-domain coefficient count

                if (aLS[slot] < 0 || aLS[slot] > SMAX)
                    throw GeometryError("S-domain coefficient count exceeds storage");

                const auto coefficient_count = static_cast<std::size_t>(aLS[slot]);

                for (std::size_t coefficient = 0; coefficient < coefficient_count; ++coefficient)
                {
                    aLA[1][slot][coefficient] = load.A[coefficient];
                    aLA[2][slot][coefficient] = load.B[coefficient];
                }

                if( aLS[slot] <= 0 )
                {
                    aLS[slot] = 1;
                    aLA[1][slot][1]=0;
                    aLA[2][slot][1]=0;
                }

                break;
            }
        }
    }

    if( env.WireRoss )
    {
        for( i = 0; i < ap->wmax; i++ )
        {
            auto& wire = ap->wdef[static_cast<std::size_t>(i)];

            if (wire.R)
            {
                const auto slot = static_cast<std::size_t>(I);
                aLS[slot] = 0;
                aLP[slot] = wire.PNo + (wire.PMax/2);

                if (aLP[slot] < 1 || aLP[slot] > N)
                    throw GeometryError("Conductor loss refers to an invalid pulse");
                // Basic rounds the lumped resistance before adding it to the matrix.
                aLA[1][slot][1] = round_to_normal_float(GetWireRoss(ap, &wire, env.WireRoss));
                aLA[2][slot][1] = 0.0;
                I++;
                NL++;
            }
        }
    }

//    Set up the feed points

    NS = ap->cmax;

    if( NS < 1 || NS > CMAX )
        throw GeometryError("Invalid source count");

    if( NS > MP )
    {
        Print( "NO. OF SOURCES EXCEEDS DIMENSION ..." );
        return 0;
    }

    const auto source_count = static_cast<std::size_t>(NS);

    for (std::size_t slot = 1; slot <= source_count; ++slot)
    {
        const auto& source = ap->cdef[slot - 1];
        const int pulse = source.PLUSNo;
        storage->ei[slot] = pulse;
        VM = source.EV;
        VP = source.DEG;

        if (pulse <= 0 || pulse > N)
        {
            Print( "PULSE NUMBER EXCEEDS NUMBER OF PULSES..." );
            return 0;
        }

        storage->l[slot]=VM*cos(VP*P0);
        storage->m[slot]=VM*sin(VP*P0);
    }

    FLG = 0;
    res.Clear();
    return 1;
}

void MininecCalculation::CalCurrent(void)
{
    S497();        // Calculate the currents
//    Application->ProcessMessages();

    Print( "FAR FIELD...");
    res.PtnF = 1;
    ZA = 0; ZC = 1; NZ = 91;        // Vertical
    AA = 0; AC = 0; NA = 0;    // Horizontal
    res.SetVert(90);        // Set up the vertical pattern at the horizontal peak
    S621();                // Calculate the radiation pattern

    ZA = 270; ZC = 1; NZ = 90;        // Vertical
    AA = 0; AC = 0; NA = 0;    // Horizontal
    res.SetVert(0);        // Set up the vertical pattern at the horizontal peak
    S621();                // Calculate the radiation pattern

    int v = res.GetVMAX();        // Find the peak of the vertical pattern (0 to 180 degrees)
    v = (v >= 90) ? v - 90 : 90 - v;
    // Refine the takeoff angle
    v++;

    if( v >= 90 )
        v = 90;
    ZA = v; ZC = -0.1; NZ = 21;    // Vertical
    AA = 0; AC = 0; NA = 0;            // Horizontal
    res.SetElv(90 - v);        // Set up the fine-resolution vertical pattern
    S621();                        // Calculate the radiation pattern

    double vv = res.GetAdjElv(env.type == 0, exeenv.FixFreeAngle);    // Get the elevation angle for the calculation
    vv = (vv >= 90) ? vv - 90 : 90 - vv;
    ZA = double(vv); ZC = 0; NZ = 0;    // Vertical
    AA = 0; AC = 1; NA = 360;        // Horizontal
    res.SetHori();        // Set up the horizontal pattern at the vertical peak
    S621();                // Calculate the radiation pattern

    Print("No Fatal Error(s)");
    res.CalcPtn(env.fbr);
}

void MininecCalculation::CalCurrentDR(void)
{
    S497();        // Calculate the currents
//    Application->ProcessMessages();

    res.PtnF = 2;
    ZA = 0; ZC = 2; NZ = 91;        // Vertical
    AA = 0; AC = 0; NA = 0;    // Horizontal
    res.SetVert(45);        // Set up the vertical pattern at the horizontal peak
    S621();                // Calculate the radiation pattern

    ZA = 270; ZC = 2; NZ = 90;        // Vertical
    AA = 0; AC = 0; NA = 0;    // Horizontal
    res.SetVert(0);        // Set up the vertical pattern at the horizontal peak
    S621();                // Calculate the radiation pattern

    int v = res.GetVMAX();            // Find the peak of the vertical pattern
    v = (v >= 90) ? v - 90 : 90 - v;
    // Refine the takeoff angle
    v++;

    if( v >= 90 )
        v = 90;
    ZA = v; ZC = -0.1; NZ = 21;    // Vertical
    AA = 0; AC = 0; NA = 0;        // Horizontal
    res.SetElv(90 - v);            // Set up the fine-resolution vertical pattern
    S621();                        // Calculate the radiation pattern

    double vv = res.GetAdjElv(env.type == 0, exeenv.FixFreeAngle);    // Get the elevation angle for the calculation
    vv = (vv >= 90) ? vv - 90 : 90 - vv;
    ZA = double(vv); ZC = 0; NZ = 0;    // Vertical
    AA = 0; AC = 2; NA = 360 / res.PtnF; // Horizontal
    res.SetHori();        // Set up the horizontal pattern at the vertical peak
    S621();                // Calculate the radiation pattern

    res.CalcPtn(env.fbr);
}

int MininecCalculation::GetPlusMax(void)
{
    return N;
}

void MininecCalculation::CalcNewPtn(void)
{
    double vv = res.ElvHPtn;
    vv = (vv >= 90) ? vv - 90 : 90 - vv;
    ZA = double(vv); ZC = 0; NZ = 0;    // Vertical
    AA = 0; AC = res.PtnF; NA = 360 / res.PtnF; // Horizontal
    res.SetHori();        // Set up the horizontal pattern at the vertical peak
    S621();                // Calculate the radiation pattern
    res.ReCalcGain(env.fbr);
}

double MininecCalculation::GetAcceptedPower()
{
    require_solution();
    return PWR;
}

std::complex<double> MininecCalculation::PulseCurrent(int pulse)
{
    require_pulse(pulse);
    return {storage->cr[static_cast<std::size_t>(pulse)], storage->ci[static_cast<std::size_t>(pulse)]};
}

int MininecCalculation::PulseWire(int pulse)
{
    require_pulse(pulse);
    const int wire = storage->wi[static_cast<std::size_t>(pulse)];

    if (wire < 1 || wire > NW)
        throw NumericalError("MININEC pulse has no wire");

    return pAp->wzdef[static_cast<std::size_t>(wire - 1)].Wno;
}

std::array<double, 3> MininecCalculation::PulsePosition(int pulse)
{
    require_pulse(pulse);
    const int wire = storage->wi[static_cast<std::size_t>(pulse)];

    if (wire < 1 || wire > NW)
        throw NumericalError("MININEC pulse has no wire");
    const int segment = 2 * wire - 1 + pulse;
    return {storage->x[static_cast<std::size_t>(segment)], storage->y[static_cast<std::size_t>(segment)], storage->z[static_cast<std::size_t>(segment)]};
}

FarFieldSample MininecCalculation::GetFarField(double zenith_deg, double azimuth_deg)
{
    require_solution();

    if (!std::isfinite(zenith_deg) || !std::isfinite(azimuth_deg))
        throw std::invalid_argument("Far-field angles must be finite");
    FieldStateGuard guard(*this);
    std::vector<FarFieldSample> samples;
    samples.reserve(1);
    far_samples = &samples;
    ZA = zenith_deg; ZC = 0; NZ = 1;
    AA = azimuth_deg; AC = 0; NA = 1;
    S621();

    if (samples.size() != 1 || !std::isfinite(samples.front().vertical_dbi) ||
        !std::isfinite(samples.front().horizontal_dbi) || !std::isfinite(samples.front().total_dbi))
        throw NumericalError("MININEC far field is not finite");

    return samples.front();
}

std::array<std::complex<double>, 3> MininecCalculation::GetNearField(
    bool magnetic, double x_m, double y_m, double z_m, double power_w)
{
    require_solution();

    if (!std::isfinite(x_m) || !std::isfinite(y_m) || !std::isfinite(z_m) ||
        !std::isfinite(power_w) || power_w < 0.0)
        throw std::invalid_argument("Near-field coordinates/power are invalid");
    FieldStateGuard guard(*this);
    const auto sample = S875(magnetic, x_m, y_m, z_m, power_w);

    for (const auto& component : sample)
    {
        if (!std::isfinite(component.real()) || !std::isfinite(component.imag()))
            throw NumericalError("MININEC near field is not finite");
    }

    return sample;
}

int MininecCalculation::InitNEC(int maximum)
{
    if (maximum < 1 || maximum > PMAX)
        return 0;

    try
    {
        const auto capacity = static_cast<std::size_t>(maximum);
        const auto count = capacity + 1;
        (void)checked_product(checked_product(count, count), 2 * sizeof(float));
        storage = std::make_unique<NecStorage>(capacity);
        return maximum;
    }
    catch (const std::bad_alloc&)
    {
        return 0;
    }
}

} // namespace qmmana::legacy

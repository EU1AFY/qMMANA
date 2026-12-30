// Derived from MMANA MiniNec3.cpp, Copyright 1999-2013 Makoto Mori. LGPL-3.0-or-later.
#include "lu_row_avx2.h"

#include <immintrin.h>

namespace qmmana::legacy
{

int update_lu_row_avx2(float* row_real, float* row_imag, const float* upper_real, const float* upper_imag,
                       double multiplier_re, double multiplier_im, int columns) noexcept
{
    const auto load = [](const float* values)
    {
        return _mm256_cvtps_pd(_mm_loadu_ps(values));
    };
    const __m256d re = _mm256_set1_pd(multiplier_re);
    const __m256d im = _mm256_set1_pd(multiplier_im);
    int column = 0;

    // Keep the double products separate and round to float after each pivot.
    for (; column + 3 < columns; column += 4)
    {
        const __m256d u_re = load(upper_real + column);
        const __m256d u_im = load(upper_imag + column);
        const __m256d delta_re = _mm256_sub_pd(_mm256_mul_pd(u_re, re), _mm256_mul_pd(u_im, im));
        const __m256d delta_im = _mm256_add_pd(_mm256_mul_pd(u_re, im), _mm256_mul_pd(u_im, re));
        _mm_storeu_ps(row_real + column, _mm256_cvtpd_ps(_mm256_sub_pd(load(row_real + column), delta_re)));
        _mm_storeu_ps(row_imag + column, _mm256_cvtpd_ps(_mm256_sub_pd(load(row_imag + column), delta_im)));
    }

    return column;
}

} // namespace qmmana::legacy

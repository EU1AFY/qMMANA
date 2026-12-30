// Derived from MMANA MiniNec3.cpp, Copyright 1999-2013 Makoto Mori. LGPL-3.0-or-later.
#pragma once

namespace qmmana::legacy
{

// Process whole groups of four and return the first column still to update.
int update_lu_row_avx2(float* row_real, float* row_imag, const float* upper_real, const float* upper_imag,
                       double multiplier_re, double multiplier_im, int columns) noexcept;

} // namespace qmmana::legacy

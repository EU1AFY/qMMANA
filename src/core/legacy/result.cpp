// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba.
// Derived from MMANA ComLib.cpp: CRes. LGPL-3.0-or-later.
#include "result.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace qmmana::legacy
{

void CRes::SetVert(int offset) noexcept
{
    pattern_kind_ = 1;
    offset_ = offset;
}

void CRes::SetElv(int offset) noexcept
{
    refined_max_ = vertical_max_;
    offset_ = offset * 10;
    pattern_kind_ = 2;
    int index = static_cast<int>(elevation_index_);

    if (index >= 90 / PtnF)
        index = 180 / PtnF - index;
    elevation_ = static_cast<float>(index * PtnF);
}

void CRes::SetHori() noexcept
{
    offset_ = 0;
    pattern_kind_ = 0;
}

void CRes::SetPtn(double vertical, double horizontal, double total)
{
    const float v = static_cast<float>(vertical);
    const float h = static_cast<float>(horizontal);
    const float gain = static_cast<float>(total);

    if (pattern_kind_ == 2)
    {
        if (refined_max_ < gain)
        {
            PtnV[0][elevation_index_] = v;
            PtnV[1][elevation_index_] = h;
            PtnV[2][elevation_index_] = gain;
            refined_max_ = gain;
            elevation_ = static_cast<float>(static_cast<double>(offset_) / 10.0);
        }
    }
    else if (pattern_kind_ == 1 && offset_ >= 0 && offset_ < 181)
    {
        const auto index = static_cast<std::size_t>(offset_);
        PtnV[0][index] = v;
        PtnV[1][index] = h;
        PtnV[2][index] = gain;
    }
    else if (pattern_kind_ == 0 && offset_ >= 0 && offset_ < 360)
    {
        const auto index = static_cast<std::size_t>(offset_);
        PtnH[0][index] = v;
        PtnH[1][index] = h;
        PtnH[2][index] = gain;
    }
    else
    {
        throw std::logic_error("MININEC pattern index is outside the result grid");
    }

    ++offset_;
}

int CRes::GetVMAX() noexcept
{
    vertical_max_ = -999999.0F;
    elevation_index_ = 0;
    const auto last_index = static_cast<std::size_t>(180 / PtnF);

    for (std::size_t i = 0; i <= last_index; ++i)
    {
        const float gain = PtnV[2][i];

        if (vertical_max_ < gain || (i > last_index / 2 && vertical_max_ == gain))
        {
            vertical_max_ = gain;
            elevation_index_ = i;
        }
    }

    return static_cast<int>(elevation_index_) * PtnF;
}

double CRes::GetAdjElv(bool free_space, bool fix_free_angle) noexcept
{
    if (elevation_ >= 90)
        elevation_ = 180 - elevation_;
    float angle = elevation_;

    if (free_space && fix_free_angle)
        angle = 0;
    else if (angle >= 87)
        angle = 45;
    ElvHPtn = angle;
    return angle;
}

void CRes::CalcPtn(int back_angles) noexcept
{
    ReCalcGain(back_angles);

    if (elevation_ >= 90)
        elevation_ = 180 - elevation_;
    result_.ELV = elevation_;
}

void CRes::ReCalcGain(int back_angles) noexcept
{
    float vertical = PtnH[0][0], horizontal = PtnH[1][0], total = PtnH[2][0];

    const auto count = static_cast<std::size_t>(360 / PtnF);

    for (std::size_t i = 1; i < count; ++i)
    {
        vertical = std::max(vertical, PtnH[0][i]);
        horizontal = std::max(horizontal, PtnH[1][i]);
        total = std::max(total, PtnH[2][i]);
    }

    result_.GAIN = std::max(std::max(vertical_max_, refined_max_), total);
    result_.MAXVP = vertical;
    result_.MAXHP = horizontal;
    CalcFB(back_angles);
}

void CRes::CalcFB(int back_angles) noexcept
{
    const auto packed = static_cast<unsigned int>(back_angles);
    const int azimuth = static_cast<int>(packed & 0xffffU);
    const int elevation = static_cast<int>(packed >> 16U);
    const int count = 360 / PtnF;
    float back = PtnH[2][static_cast<std::size_t>(180 / PtnF)];

    if (packed)
    {
        int index = (180 - azimuth / 2) / PtnF;

        for (int i = 0; i <= azimuth; i += PtnF, ++index)
        {
            back = std::max(back, PtnH[2][static_cast<std::size_t>(index % count)]);
        }

        for (int i = 0; i <= elevation; i += PtnF)
        {
            back = std::max(back, PtnV[2][static_cast<std::size_t>(i / PtnF)]);
        }
    }

    result_.FB = PtnH[2][0] - back;
}

void CRes::ClearCur() noexcept
{
    current_.fill(NULLF);
    current_sign_.fill(0);
    real_max_ = imaginary_max_ = 0;
    current_count_ = 0;
}

void CRes::SetCur(ANTDEF* antenna, std::size_t index, double real, double imaginary, double magnitude) noexcept
{
    if (std::cmp_greater_equal(index, antenna->wzmax))
        return;

    const int pulse = antenna->wzdef[index].PNo;

    if (pulse < 1 || pulse > PMAX)
        return;

    const auto slot = static_cast<std::size_t>(pulse - 1);

    if (current_[slot] == NULLF)
        SetCur(slot, real, imaginary, magnitude);
}

void CRes::SetCur(std::size_t index, double real, double imaginary, double magnitude) noexcept
{
    if (index >= current_.size())
        return;

    if (real < 0)
        current_sign_[index] |= 1;

    if (imaginary < 0)
        current_sign_[index] |= 2;

    real_max_ = std::max(real_max_, std::abs(real));
    imaginary_max_ = std::max(imaginary_max_, std::abs(imaginary));
    current_[index] = static_cast<float>(magnitude);
    current_count_ = index + 1;
}

void CRes::FinishCur() noexcept
{
    const int sign = real_max_ > imaginary_max_ ? 1 : 2;

    for (std::size_t i = 0; i < current_count_; ++i)
    {
        if ((current_sign_[i] & sign) != 0)
            current_[i] = -current_[i];
    }
}

} // namespace qmmana::legacy

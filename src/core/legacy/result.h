// Derived from MMANA ComLib.h: CRes and RESL.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#pragma once

#include "legacy.h"

#include <array>
#include <cstddef>
#include <span>

namespace qmmana::legacy
{

struct RESL
{
    float FQ = NULLF;
    float R = NULLF;
    float JX = NULLF;
    float SWR = NULLF;
    float GAIN = NULLF;
    float FB = NULLF;
    float ELV = NULLF;
    float MAXVP = NULLF;
    float MAXHP = NULLF;
};

class CRes
{
public:
    int PtnF = 1;
    std::array<std::array<float, 181>, 3> PtnV{};
    std::array<std::array<float, 360>, 3> PtnH{};
    float ElvHPtn{};

    RESL* GetResP() noexcept
    {
        return &result_;
    }

    void Clear() noexcept
    {
        result_ = {};
    }

    void SetVert(int offset) noexcept;
    void SetElv(int offset) noexcept;
    void SetHori() noexcept;
    void SetPtn(double vertical, double horizontal, double total);
    int GetVMAX() noexcept;
    double GetAdjElv(bool free_space, bool fix_free_angle) noexcept;
    void CalcPtn(int back_angles) noexcept;
    void ReCalcGain(int back_angles) noexcept;
    void ClearCur() noexcept;
    void SetCur(ANTDEF* antenna, std::size_t index, double real, double imaginary, double magnitude) noexcept;
    void SetCur(std::size_t index, double real, double imaginary, double magnitude) noexcept;
    void FinishCur() noexcept;
    [[nodiscard]] std::span<const float> display_currents() const noexcept
    {
        return current_;
    }

private:
    void CalcFB(int back_angles) noexcept;
    RESL result_{};
    int offset_{}, pattern_kind_{};
    std::size_t elevation_index_{};
    float vertical_max_{}, refined_max_{}, elevation_{};
    std::array<float, PMAX> current_{};
    std::array<unsigned char, PMAX> current_sign_{};
    double real_max_{}, imaginary_max_{};
    std::size_t current_count_ = 0;
};

} // namespace qmmana::legacy

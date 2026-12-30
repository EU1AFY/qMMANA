#pragma once

#include <algorithm>
#include <cstddef>
#include <thread>

namespace qmmana::legacy
{

// The caller handles one task even if the processor count is unknown.
constexpr std::size_t calculation_task_count(
    std::size_t useful_tasks, std::size_t logical_processors = std::thread::hardware_concurrency()) noexcept
{
    return std::max(std::size_t{1}, std::min(useful_tasks, logical_processors));
}

} // namespace qmmana::legacy

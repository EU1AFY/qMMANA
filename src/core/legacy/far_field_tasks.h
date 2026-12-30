#pragma once

#include <qmmana/core/solver/solver_error.h>

#include <algorithm>
#include <cstddef>
#include <future>
#include <stop_token>
#include <thread>
#include <vector>

namespace qmmana::legacy
{

// Each task owns a disjoint range. The caller also processes a range and
// waits for all tasks before either returning or reporting cancellation.
template<class Sample>
void for_each_far_field_direction(std::size_t count, std::size_t pulse_count,
                                  std::stop_token stop, const Sample& sample)
{
    constexpr std::size_t pulses_per_task = 4096;
    static const std::size_t concurrency = std::clamp(std::thread::hardware_concurrency(), 1U, 16U);
    const auto useful_tasks = std::min(count * pulse_count / pulses_per_task, count);
    const auto tasks = std::clamp(useful_tasks, std::size_t{1}, concurrency);
    const auto calculate = [&sample, stop](std::size_t first, std::size_t last)
    {
        for (auto i = first; i < last && !stop.stop_requested(); ++i)
            sample(i);
    };

    std::vector<std::future<void>> workers;
    workers.reserve(tasks - 1);
    std::size_t first = 0;

    for (std::size_t i = 1; i < tasks && !stop.stop_requested(); ++i)
    {
        const auto last = count * i / tasks;
        // Allow deferred execution if the system cannot supply another worker.
        workers.push_back(std::async(std::launch::async | std::launch::deferred, calculate, first, last));
        first = last;
    }

    calculate(first, count);

    for (auto& worker : workers)
        worker.get();

    if (stop.stop_requested())
        throw SolverError(SolverErrorCode::cancelled, "Calculation cancelled");
}

} // namespace qmmana::legacy

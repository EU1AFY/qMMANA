#pragma once

#include <qmmana/core/calculation_runner.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>

namespace
{

using namespace std::chrono_literals;

class ControlledUiCalculation
{
public:
    qmmana::CalculationRunner::Executor executor()
    {
        return [this](const qmmana::AntennaModel& model,
                      const qmmana::CalculationParameters&,
                      const qmmana::CalculationCallbacks& callbacks)
        {
            callbacks.progress(qmmana::CalculationStage::solving);
            std::unique_lock lock(mutex_);
            entered_ = true;
            condition_.notify_all();
            const bool released = condition_.wait_for(lock, callbacks.stop_token, 2s,
                [this]
            {
                return released_;
            });

            stopped_ = callbacks.stop_token.stop_requested();

            if (!released && !stopped_)
            {
                throw std::runtime_error("UI calculation release timed out");
            }

            qmmana::CalculationResult result;
            result.frequency_mhz = model.frequency_mhz;
            result.resistance_ohm = 73.0F;
            result.reactance_ohm = 0.0F;
            result.swr = 1.46F;
            result.gain_dbi = 2.15F;
            result.front_to_back_db = 0.0F;
            result.elevation_deg = 0.0F;
            result.accepted_power_w = 1;
            result.pattern_step_deg = 2;

            for (auto& pattern : result.horizontal_pattern)
                pattern.assign(180, 0);

            for (auto& pattern : result.vertical_pattern)
                pattern.assign(91, 0);

            return result;
        };
    }

    bool wait_entered()
    {
        std::unique_lock lock(mutex_);
        return condition_.wait_for(lock, 2s, [this]
        {
            return entered_;
        });
    }

    void release()
    {
        std::lock_guard lock(mutex_);
        released_ = true;
        condition_.notify_all();
    }

    bool stopped()
    {
        std::lock_guard lock(mutex_);
        return stopped_;
    }

private:
    std::mutex mutex_;
    std::condition_variable_any condition_;
    bool entered_ = false;
    bool released_ = false;
    bool stopped_ = false;
};

} // namespace

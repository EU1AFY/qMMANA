#pragma once

#include <qmmana/core/calculation_runner.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>

namespace
{

using namespace std::chrono_literals;

// A real dependency boundary with explicit entry/release signals. Its bounded
// wait also observes stop requests so failed assertions cannot strand a worker.
class ControlledCalculation
{
public:
    qmmana::CalculationResult calculate(
        const qmmana::AntennaModel& model, const qmmana::CalculationParameters& parameters,
        const qmmana::CalculationCallbacks& callbacks)
    {
        callbacks.progress(qmmana::CalculationStage::preparing);
        if (callbacks.log)
            callbacks.log("Preparing snapshot");
        std::unique_lock lock(mutex_);
        captured_model_ = model;
        captured_parameters_ = parameters;
        entered_ = true;
        condition_.notify_all();
        const bool released = condition_.wait_for(lock, callbacks.stop_token, 2s, [this]
        {
            return released_;
        });

        stopped_ = callbacks.stop_token.stop_requested();

        if (!released && !stopped_)
            throw std::runtime_error("Controlled calculation release timed out");
        qmmana::CalculationResult result;
        result.frequency_mhz = parameters.frequency_mhz;
        // Deliberately return even after stop: the runner must suppress this.
        return result;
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

    qmmana::AntennaModel captured_model()
    {
        std::lock_guard lock(mutex_);
        return captured_model_;
    }

    qmmana::CalculationParameters captured_parameters()
    {
        std::lock_guard lock(mutex_);
        return captured_parameters_;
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
    qmmana::AntennaModel captured_model_;
    qmmana::CalculationParameters captured_parameters_;
};

} // namespace

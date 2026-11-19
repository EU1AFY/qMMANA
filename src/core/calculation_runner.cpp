#include <qmmana/core/calculation_runner.h>

#include <exception>
#include <stdexcept>
#include <utility>

namespace qmmana
{

CalculationRunner::CalculationRunner(Executor executor)
    : CalculationRunner(std::move(executor), calculate_frequency_sweep)
{
}

CalculationRunner::CalculationRunner(Executor executor, SweepExecutor sweep_executor)
    : CalculationRunner(std::move(executor), std::move(sweep_executor),
        [](const MaoDocument& document, bool fix_free_space_elevation, const CalculationCallbacks& callbacks)
        {
            return optimize_mao(document, fix_free_space_elevation, callbacks);
        })
{
}

CalculationRunner::CalculationRunner(Executor executor, SweepExecutor sweep_executor,
                                     OptimizationExecutor optimization_executor)
    : executor_(std::move(executor)), sweep_executor_(std::move(sweep_executor)),
      optimization_executor_(std::move(optimization_executor))
{
    if (!executor_)
        throw std::invalid_argument("Calculation executor must be callable");
    if (!sweep_executor_)
        throw std::invalid_argument("Frequency sweep executor must be callable");
    if (!optimization_executor_)
        throw std::invalid_argument("Optimization executor must be callable");
    worker_ = std::jthread([this](std::stop_token token)
    {
        run(token);
    });
}

CalculationRunner::~CalculationRunner()
{
    request_cancel();
    worker_.request_stop();
    condition_.notify_all();
}

std::optional<std::uint64_t> CalculationRunner::start(
    AntennaModel model, CalculationParameters parameters, std::uint64_t document_revision)
{
    return start_job(AntennaJob{std::move(model), std::move(parameters), std::nullopt}, document_revision);
}

std::optional<std::uint64_t> CalculationRunner::start_sweep(
    AntennaModel model, FrequencySweepParameters sweep, CalculationParameters parameters,
    std::uint64_t document_revision)
{
    return start_job(AntennaJob{std::move(model), std::move(parameters), std::move(sweep)}, document_revision);
}

std::optional<std::uint64_t> CalculationRunner::start_optimization(
    MaoDocument document, bool fix_free_space_elevation, std::uint64_t document_revision)
{
    return start_job(OptimizationJob{std::move(document), fix_free_space_elevation}, document_revision);
}

std::optional<std::uint64_t> CalculationRunner::start_job(JobInput input, std::uint64_t document_revision)
{
    std::lock_guard lock(mutex_);

    if (state_ != CalculationRunnerState::idle)
        return std::nullopt;

    cancellation_ = std::stop_source{};
    const auto id = next_id_++;
    pending_.emplace(Job{std::move(input), id, document_revision, cancellation_.get_token()});
    state_ = CalculationRunnerState::running;
    condition_.notify_all();
    return id;
}

void CalculationRunner::request_cancel()
{
    std::stop_source cancellation{std::nostopstate};
    {
        std::lock_guard lock(mutex_);

        if (state_ != CalculationRunnerState::running && state_ != CalculationRunnerState::cancelling)
            return;

        state_ = CalculationRunnerState::cancelling;
        cancellation = cancellation_;
    }

    // stop callbacks may execute synchronously: never invoke them under mutex_.
    cancellation.request_stop();
}

CalculationRunnerState CalculationRunner::state() const
{
    std::lock_guard lock(mutex_);
    return state_;
}

CalculationUpdates CalculationRunner::take_updates()
{
    std::lock_guard lock(mutex_);
    CalculationUpdates output;
    output.progress.swap(updates_.progress);
    output.messages.swap(updates_.messages);
    output.completion.swap(updates_.completion);

    if (output.completion)
        state_ = CalculationRunnerState::idle;

    return output;
}

bool CalculationRunner::wait_for_completion(std::chrono::milliseconds timeout)
{
    std::unique_lock lock(mutex_);
    return condition_.wait_for(lock, timeout, [this]
    {
        return state_ == CalculationRunnerState::finished;
    });
}

void CalculationRunner::run(std::stop_token stop_token)
{
    for (;;)
    {
        std::optional<Job> job;
        {
            std::unique_lock lock(mutex_);
            condition_.wait(lock, stop_token, [this]
            {
                return pending_.has_value();
            });

            if (stop_token.stop_requested())
                return;

            job.swap(pending_);
        }

        CalculationCompletion completion;
        completion.job_id = job->id;
        completion.document_revision = job->revision;
        const auto* const antenna = std::get_if<AntennaJob>(&job->input);
        CalculationCallbacks callbacks;
        callbacks.stop_token = job->stop_token;
        callbacks.progress = [this](CalculationStage stage)
        {
            std::lock_guard lock(mutex_);
            updates_.progress.push_back(stage);
        };

        // Repeated MININEC solves report progress and failures without logging
        // the solver's messages for every frequency or candidate.
        if (antenna && !antenna->sweep)
        {
            callbacks.log = [this](std::string_view message)
            {
                std::lock_guard lock(mutex_);
                updates_.messages.emplace_back(message);
            };
        }

        try
        {
            if (job->stop_token.stop_requested())
            {
                throw SolverError(SolverErrorCode::cancelled, "Calculation cancelled");
            }

            if (!antenna)
            {
                const auto& optimization = std::get<OptimizationJob>(job->input);
                completion.optimization = optimization_executor_(
                    optimization.document, optimization.fix_free_space_elevation, callbacks);
            }
            else if (antenna->sweep)
                completion.sweep = sweep_executor_(antenna->model, *antenna->sweep, antenna->parameters, callbacks);
            else
                completion.result = executor_(antenna->model, antenna->parameters, callbacks);
            completion.outcome = CalculationOutcome::succeeded;
        }
        catch (const SolverError& error)
        {
            completion.outcome = error.code() == SolverErrorCode::cancelled
                ? CalculationOutcome::cancelled : CalculationOutcome::failed;
            completion.error_code = error.code();
            completion.error_message = error.what();
        }
        catch (const std::exception& error)
        {
            completion.error_message = error.what();
        }
        catch (...)
        {
            completion.error_message = "Unknown calculation failure";
        }

        {
            std::lock_guard lock(mutex_);

            // Cancellation that wins the publication lock also suppresses a
            // result from an executor that only checks cancellation on return.
            if (state_ == CalculationRunnerState::cancelling)
            {
                completion.outcome = CalculationOutcome::cancelled;
                completion.error_code = SolverErrorCode::cancelled;
                completion.error_message = "Calculation cancelled";
                completion.result.reset();
                completion.sweep.reset();
                completion.optimization.reset();
            }

            updates_.completion = std::move(completion);
            state_ = CalculationRunnerState::finished;
        }

        condition_.notify_all();
    }
}

} // namespace qmmana

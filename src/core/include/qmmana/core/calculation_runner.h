#pragma once

#include <qmmana/core/frequency_sweep.h>
#include <qmmana/core/optimization.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace qmmana
{

enum class CalculationRunnerState
{
    idle,
    running,
    cancelling,
    finished
};
enum class CalculationOutcome
{
    succeeded,
    cancelled,
    failed
};

struct CalculationCompletion
{
    std::uint64_t job_id = 0;
    std::uint64_t document_revision = 0;
    CalculationOutcome outcome = CalculationOutcome::failed;
    std::optional<CalculationResult> result;
    std::optional<SolverErrorCode> error_code;
    std::string error_message;
    std::optional<std::vector<FrequencySweepPoint>> sweep;
    std::optional<MaoOptimizationResult> optimization;
};

struct CalculationUpdates
{
    std::vector<CalculationStage> progress;
    std::vector<std::string> messages;
    std::optional<CalculationCompletion> completion;
};

// Owns a single worker. Inputs are copied/moved into each job; the worker only
// writes its own updates, never calls UI handlers. All public methods except
// destruction are thread safe. The owner must stop using the runner before
// destroying it. Destruction requests cancellation and joins cooperatively.
class CalculationRunner
{
public:
    // Executors follow the synchronous callback contract of their solver.
    // They must not retain references to inputs or callbacks after returning.
    using Executor = std::function<CalculationResult(
        const AntennaModel&, const CalculationParameters&, const CalculationCallbacks&)>;
    using SweepExecutor = std::function<std::vector<FrequencySweepPoint>(
        const AntennaModel&, const FrequencySweepParameters&, const CalculationParameters&,
        const CalculationCallbacks&)>;
    using OptimizationExecutor = std::function<MaoOptimizationResult(
        const MaoDocument&, bool fix_free_space_elevation, const CalculationCallbacks&)>;

    explicit CalculationRunner(Executor executor = calculate_antenna);
    CalculationRunner(Executor executor, SweepExecutor sweep_executor);
    CalculationRunner(Executor executor, SweepExecutor sweep_executor, OptimizationExecutor optimization_executor);
    ~CalculationRunner();
    CalculationRunner(const CalculationRunner&) = delete;
    CalculationRunner& operator=(const CalculationRunner&) = delete;

    // The start methods share the worker and reject another start until the
    // previous completion has been consumed.
    [[nodiscard]] std::optional<std::uint64_t> start(
        AntennaModel model, CalculationParameters parameters, std::uint64_t document_revision);
    [[nodiscard]] std::optional<std::uint64_t> start_sweep(
        AntennaModel model, FrequencySweepParameters sweep, CalculationParameters parameters,
        std::uint64_t document_revision);
    [[nodiscard]] std::optional<std::uint64_t> start_optimization(
        MaoDocument document, bool fix_free_space_elevation, std::uint64_t document_revision);
    void request_cancel();
    [[nodiscard]] CalculationRunnerState state() const;
    // Consuming a completion returns the runner to idle. The UI must compare
    // both job_id and document_revision with its current document before use.
    [[nodiscard]] CalculationUpdates take_updates();
    // Waits only for an unconsumed completion; useful for non-UI callers.
    [[nodiscard]] bool wait_for_completion(std::chrono::milliseconds timeout);

private:
    struct AntennaJob
    {
        AntennaModel model;
        CalculationParameters parameters;
        std::optional<FrequencySweepParameters> sweep;
    };

    struct OptimizationJob
    {
        MaoDocument document;
        bool fix_free_space_elevation;
    };

    using JobInput = std::variant<AntennaJob, OptimizationJob>;

    struct Job
    {
        JobInput input;
        std::uint64_t id;
        std::uint64_t revision;
        std::stop_token stop_token;
    };

    std::optional<std::uint64_t> start_job(JobInput input, std::uint64_t document_revision);
    void run(std::stop_token stop_token);

    Executor executor_;
    SweepExecutor sweep_executor_;
    OptimizationExecutor optimization_executor_;
    mutable std::mutex mutex_;
    std::condition_variable_any condition_;
    CalculationRunnerState state_ = CalculationRunnerState::idle;
    std::uint64_t next_id_ = 1;
    std::stop_source cancellation_;
    std::optional<Job> pending_;
    CalculationUpdates updates_;
    // Last member: joins before any state used by run() is destroyed.
    std::jthread worker_;
};

} // namespace qmmana

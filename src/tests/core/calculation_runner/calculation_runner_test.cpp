#include "controlled_calculation.h"

#include <qmmana/core/calculation_runner.h>

#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{

using namespace std::chrono_literals;

TEST(CalculationRunner, OwnsInputSnapshotAndRejectsAnotherJobUntilCompletionIsConsumed)
{
    ControlledCalculation calculation;
    qmmana::CalculationRunner runner([&calculation](const auto& model, const auto& parameters, const auto& callbacks)
    {
        return calculation.calculate(model, parameters, callbacks);
    });

    qmmana::AntennaModel model;
    model.name = "Original document";
    qmmana::CalculationParameters parameters;
    parameters.frequency_mhz = 21.05;

    const auto job = runner.start(model, parameters, 42);
    ASSERT_TRUE(job.has_value());
    model.name = "Edited document";
    parameters.frequency_mhz = 28.05;
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_EQ(calculation.captured_model().name, "Original document");
    EXPECT_DOUBLE_EQ(calculation.captured_parameters().frequency_mhz, 21.05);
    EXPECT_FALSE(runner.start(model, parameters, 43).has_value());
    EXPECT_FALSE(runner.start_sweep(model, {14.05, 14.15, 0.1}, parameters, 43).has_value());

    calculation.release();
    ASSERT_TRUE(runner.wait_for_completion(2s));
    EXPECT_EQ(runner.state(), qmmana::CalculationRunnerState::finished);
    runner.request_cancel(); // A completed result is no longer cancellable.
    EXPECT_FALSE(runner.start(model, parameters, 43).has_value());
    const auto updates = runner.take_updates();
    ASSERT_TRUE(updates.completion.has_value());
    EXPECT_EQ(updates.completion->job_id, *job);
    EXPECT_EQ(updates.completion->document_revision, 42U);
    EXPECT_EQ(updates.completion->outcome, qmmana::CalculationOutcome::succeeded);
    ASSERT_TRUE(updates.completion->result.has_value());
    EXPECT_FALSE(updates.completion->sweep.has_value());
    EXPECT_DOUBLE_EQ(updates.completion->result->frequency_mhz, 21.05);
    EXPECT_EQ(runner.state(), qmmana::CalculationRunnerState::idle);
    EXPECT_FALSE(runner.take_updates().completion.has_value());
}

TEST(CalculationRunner, TransfersProgressAndOwnedMessagesWithoutCallingTheConsumer)
{
    ControlledCalculation calculation;
    qmmana::CalculationRunner runner([&calculation](const auto& model, const auto& parameters, const auto& callbacks)
    {
        return calculation.calculate(model, parameters, callbacks);
    });

    ASSERT_TRUE(runner.start({}, {}, 1).has_value());
    ASSERT_TRUE(calculation.wait_entered());

    const auto updates = runner.take_updates();
    EXPECT_EQ(updates.progress, std::vector<qmmana::CalculationStage>{qmmana::CalculationStage::preparing});
    EXPECT_EQ(updates.messages, std::vector<std::string>{"Preparing snapshot"});
    EXPECT_FALSE(updates.completion.has_value());
    EXPECT_TRUE(runner.take_updates().messages.empty());
    EXPECT_EQ(runner.state(), qmmana::CalculationRunnerState::running);

    calculation.release();
    EXPECT_TRUE(runner.wait_for_completion(2s));
}

TEST(CalculationRunner, CancellationSuppressesAResultReturnedByTheDependency)
{
    ControlledCalculation calculation;
    qmmana::CalculationRunner runner([&calculation](const auto& model, const auto& parameters, const auto& callbacks)
    {
        return calculation.calculate(model, parameters, callbacks);
    });

    ASSERT_TRUE(runner.start({}, {}, 7).has_value());
    ASSERT_TRUE(calculation.wait_entered());

    runner.request_cancel();
    runner.request_cancel();

    ASSERT_TRUE(runner.wait_for_completion(2s));
    EXPECT_TRUE(calculation.stopped());
    const auto updates = runner.take_updates();
    ASSERT_TRUE(updates.completion.has_value());
    EXPECT_EQ(updates.completion->outcome, qmmana::CalculationOutcome::cancelled);
    EXPECT_EQ(updates.completion->error_code, qmmana::SolverErrorCode::cancelled);
    EXPECT_FALSE(updates.completion->result.has_value());
}

TEST(CalculationRunner, PublishesSweepResultsForTheRequestedSnapshot)
{
    ControlledCalculation calculation;
    qmmana::CalculationRunner runner(qmmana::calculate_antenna,
        [&calculation](const auto& model, const auto& sweep, const auto& parameters, const auto& callbacks)
    {
        static_cast<void>(calculation.calculate(model, parameters, callbacks));
        return std::vector<qmmana::FrequencySweepPoint>{{.frequency_mhz = sweep.start_mhz},
                                                        {.frequency_mhz = sweep.stop_mhz}};
    });

    qmmana::AntennaModel model;
    model.name = "Original sweep document";
    qmmana::FrequencySweepParameters sweep{14.05, 14.15, 0.1};
    const auto job = runner.start_sweep(model, sweep, {}, 19);
    ASSERT_TRUE(job.has_value());
    model.name = "Edited document";
    sweep.stop_mhz = 14.25;
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_EQ(calculation.captured_model().name, "Original sweep document");
    EXPECT_FALSE(runner.start({}, {}, 20).has_value());

    calculation.release();
    ASSERT_TRUE(runner.wait_for_completion(2s));
    EXPECT_FALSE(runner.start({}, {}, 20).has_value());
    const auto updates = runner.take_updates();
    ASSERT_TRUE(updates.completion.has_value());
    EXPECT_EQ(updates.completion->job_id, *job);
    EXPECT_EQ(updates.completion->document_revision, 19U);
    EXPECT_EQ(updates.completion->outcome, qmmana::CalculationOutcome::succeeded);
    EXPECT_FALSE(updates.completion->result.has_value());
    ASSERT_TRUE(updates.completion->sweep.has_value());
    ASSERT_EQ(updates.completion->sweep->size(), 2U);
    EXPECT_DOUBLE_EQ(updates.completion->sweep->back().frequency_mhz, 14.15);
    EXPECT_TRUE(updates.messages.empty());
    EXPECT_EQ(runner.state(), qmmana::CalculationRunnerState::idle);
}

TEST(CalculationRunner, CancellationSuppressesSweepDataReturnedByTheDependency)
{
    ControlledCalculation calculation;
    qmmana::CalculationRunner runner(qmmana::calculate_antenna,
        [&calculation](const auto& model, const auto& sweep, const auto& parameters, const auto& callbacks)
    {
        static_cast<void>(calculation.calculate(model, parameters, callbacks));
        return std::vector<qmmana::FrequencySweepPoint>{{.frequency_mhz = sweep.start_mhz}};
    });

    ASSERT_TRUE(runner.start_sweep({}, {14.05, 14.15, 0.1}, {}, 7).has_value());
    ASSERT_TRUE(calculation.wait_entered());
    runner.request_cancel();

    ASSERT_TRUE(runner.wait_for_completion(2s));
    EXPECT_TRUE(calculation.stopped());
    const auto updates = runner.take_updates();
    ASSERT_TRUE(updates.completion.has_value());
    EXPECT_EQ(updates.completion->outcome, qmmana::CalculationOutcome::cancelled);
    EXPECT_EQ(updates.completion->error_code, qmmana::SolverErrorCode::cancelled);
    EXPECT_FALSE(updates.completion->sweep.has_value());
}

TEST(CalculationRunner, OptimizationOwnsItsSnapshotAndBlocksOtherJobsUntilConsumed)
{
    ControlledCalculation calculation;
    qmmana::CalculationRunner runner(qmmana::calculate_antenna, qmmana::calculate_frequency_sweep,
        [&calculation](const qmmana::MaoDocument& sheet, bool fix, const qmmana::CalculationCallbacks& callbacks)
    {
        qmmana::CalculationParameters parameters;
        parameters.fix_free_space_elevation = fix;
        qmmana::MaoOptimizationResult result;
        result.calculation = calculation.calculate(sheet.antenna.model, parameters, callbacks);
        result.document = sheet;
        return result;
    });
    qmmana::MaoDocument sheet;
    sheet.antenna.model.name = "Original optimization input";
    const auto job = runner.start_optimization(sheet, false, 21);
    ASSERT_TRUE(job.has_value());
    sheet.antenna.model.name = "Edited input";
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_EQ(calculation.captured_model().name, "Original optimization input");
    EXPECT_FALSE(calculation.captured_parameters().fix_free_space_elevation);
    EXPECT_FALSE(runner.start({}, {}, 22).has_value());
    EXPECT_FALSE(runner.start_sweep({}, {}, {}, 22).has_value());

    calculation.release();
    ASSERT_TRUE(runner.wait_for_completion(2s));
    EXPECT_FALSE(runner.start_optimization(sheet, true, 22).has_value());
    const auto updates = runner.take_updates();
    ASSERT_TRUE(updates.completion.has_value());
    EXPECT_EQ(updates.completion->job_id, *job);
    EXPECT_EQ(updates.completion->document_revision, 21U);
    EXPECT_EQ(updates.completion->outcome, qmmana::CalculationOutcome::succeeded);
    ASSERT_TRUE(updates.completion->optimization.has_value());
    EXPECT_EQ(updates.completion->optimization->document.antenna.model.name, "Original optimization input");
    EXPECT_EQ(runner.state(), qmmana::CalculationRunnerState::idle);
}

TEST(CalculationRunner, SuppressesOptimizationDataWhenCancelled)
{
    ControlledCalculation calculation;
    qmmana::CalculationRunner runner(qmmana::calculate_antenna, qmmana::calculate_frequency_sweep,
        [&calculation](const auto& sheet, bool, const auto& callbacks)
    {
        qmmana::MaoOptimizationResult result;
        result.calculation = calculation.calculate(sheet.antenna.model, {}, callbacks);
        return result;
    });

    ASSERT_TRUE(runner.start_optimization({}, true, 7).has_value());
    ASSERT_TRUE(calculation.wait_entered());
    runner.request_cancel();

    ASSERT_TRUE(runner.wait_for_completion(2s));
    EXPECT_TRUE(calculation.stopped());
    const auto updates = runner.take_updates();
    ASSERT_TRUE(updates.completion.has_value());
    EXPECT_EQ(updates.completion->outcome, qmmana::CalculationOutcome::cancelled);
    EXPECT_FALSE(updates.completion->optimization.has_value());
}

TEST(CalculationRunner, PreservesSolverFailureAndCanCalculateAgain)
{
    int calls = 0; // Accessed by the single worker only.
    qmmana::CalculationRunner runner([&calls](const auto&, const auto&, const auto&)
    {
        if (++calls == 1)
        {
            throw qmmana::SolverError(qmmana::SolverErrorCode::numerical_failure, "Singular matrix");
        }

        qmmana::CalculationResult result;
        result.frequency_mhz = 14.05;
        return result;
    });

    const auto first_job = runner.start({}, {}, 1);
    ASSERT_TRUE(first_job.has_value());
    ASSERT_TRUE(runner.wait_for_completion(2s));
    const auto failure = runner.take_updates();
    ASSERT_TRUE(failure.completion.has_value());
    EXPECT_EQ(failure.completion->outcome, qmmana::CalculationOutcome::failed);
    EXPECT_EQ(failure.completion->error_code, qmmana::SolverErrorCode::numerical_failure);
    EXPECT_EQ(failure.completion->error_message, "Singular matrix");
    EXPECT_FALSE(failure.completion->result.has_value());

    const auto second_job = runner.start({}, {}, 2);
    ASSERT_TRUE(second_job.has_value());
    EXPECT_NE(*first_job, *second_job);
    ASSERT_TRUE(runner.wait_for_completion(2s));
    const auto success = runner.take_updates();
    ASSERT_TRUE(success.completion.has_value());
    EXPECT_EQ(success.completion->outcome, qmmana::CalculationOutcome::succeeded);
    EXPECT_TRUE(success.completion->result.has_value());
}

TEST(CalculationRunner, ContainsUnexpectedDependencyExceptions)
{
    qmmana::CalculationRunner runner([](const auto&, const auto&, const auto&) -> qmmana::CalculationResult
    {
        throw std::logic_error("Observer failed");
    });

    ASSERT_TRUE(runner.start({}, {}, 1).has_value());
    ASSERT_TRUE(runner.wait_for_completion(2s));

    const auto updates = runner.take_updates();
    ASSERT_TRUE(updates.completion.has_value());
    EXPECT_EQ(updates.completion->outcome, qmmana::CalculationOutcome::failed);
    EXPECT_EQ(updates.completion->error_message, "Observer failed");
    EXPECT_FALSE(updates.completion->error_code.has_value());
    EXPECT_FALSE(updates.completion->result.has_value());
}

TEST(CalculationRunner, DestructionRequestsStopAndJoinsTheActiveDependency)
{
    ControlledCalculation calculation;
    {
        qmmana::CalculationRunner runner([&calculation](const auto& model, const auto& parameters, const auto& callbacks)
        {
            return calculation.calculate(model, parameters, callbacks);
        });

        ASSERT_TRUE(runner.start({}, {}, 1).has_value());
        ASSERT_TRUE(calculation.wait_entered());
    }

    EXPECT_TRUE(calculation.stopped());
}

TEST(SolverCancellation, RejectsAnAlreadyCancelledCalculationBeforePreparation)
{
    std::stop_source cancellation;
    cancellation.request_stop();
    qmmana::CalculationCallbacks callbacks;
    callbacks.stop_token = cancellation.get_token();
    bool prepared = false;
    callbacks.progress = [&prepared](auto)
    {
        prepared = true;
    };

    try
    {
        static_cast<void>(qmmana::calculate_antenna({}, {}, callbacks));
        FAIL() << "Expected cancelled calculation";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::cancelled);
    }

    EXPECT_FALSE(prepared);
}

TEST(SolverCancellation, ObservesCancellationAtTheBoundaryBeforeTheMatrixCalculation)
{
    qmmana::AntennaModel model;
    model.wires = {{0, -5.1, 0, 0, 5.1, 0, 0.001, 20}};
    model.sources = {{"w1c", 0, 1}};
    std::stop_source cancellation;
    qmmana::CalculationCallbacks callbacks;
    callbacks.stop_token = cancellation.get_token();
    callbacks.progress = [&cancellation](auto stage)
    {
        if (stage == qmmana::CalculationStage::solving)
            cancellation.request_stop();
    };

    try
    {
        static_cast<void>(qmmana::calculate_antenna(model, {}, callbacks));
        FAIL() << "Expected cancelled calculation";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::cancelled);
    }

    // A subsequent calculation must not inherit the cancelled job's token.
    EXPECT_NO_THROW(static_cast<void>(qmmana::calculate_antenna(model)));
}

} // namespace

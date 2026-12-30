// Stack preparation derived from MMANA Main.cpp: Stack/AddWireNo.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include <qmmana/core/solver.h>
#include <qmmana/core/composite_profile.h>
#include <qmmana/core/field_grid.h>

#include "antenna_stack_detail.h"
#include "legacy/legacy.h"
#include "legacy/mininec.h"
#include "legacy/result.h"
#include "solver_detail.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace qmmana
{

struct FarFieldSolution
{
    AntennaModel model;
    bool fix_free_space_elevation;
    std::optional<double> horizontal_elevation_deg;
    CalculationResult result;
    std::shared_ptr<const legacy::FarField> field;
};

namespace
{

std::mutex solver_mutex;
thread_local bool calculating = false;

struct CalculationGuard
{
    CalculationGuard()
    {
        calculating = true;
    }

    ~CalculationGuard()
    {
        calculating = false;
    }

    CalculationGuard(const CalculationGuard&) = delete;
    CalculationGuard& operator=(const CalculationGuard&) = delete;
};

[[noreturn]] void fail(SolverErrorCode code, const std::string& message)
{
    throw SolverError(code, message);
}

void check_cancelled(const CalculationCallbacks& callbacks)
{
    if (callbacks.stop_token.stop_requested())
    {
        fail(SolverErrorCode::cancelled, "Calculation cancelled");
    }
}

void validate_parameters(const AntennaModel& model, const CalculationParameters& parameters)
{
    const auto issues = validate_antenna_model(model, ValidationMode::calculation);

    if (!issues.empty())
        fail(SolverErrorCode::invalid_model, issues.front().field + ": " + issues.front().message);

    if (!std::isfinite(parameters.frequency_mhz) || parameters.frequency_mhz < 0 ||
        (parameters.pattern_step_deg != 1 && parameters.pattern_step_deg != 2))
    {
        fail(SolverErrorCode::invalid_parameters, "Require a nonnegative finite frequency and a pattern step of 1 or 2 degrees");
    }

    if (model.environment.back_azimuth_deg > 360 || model.environment.back_elevation_deg > 180)
    {
        fail(SolverErrorCode::invalid_model, "Front-to-back comparison exceeds the pattern grid");
    }

    if (parameters.horizontal_elevation_deg &&
        (!std::isfinite(*parameters.horizontal_elevation_deg) || *parameters.horizontal_elevation_deg < -90 ||
         *parameters.horizontal_elevation_deg > 90 || (model.environment.type && *parameters.horizontal_elevation_deg < 0)))
    {
        fail(SolverErrorCode::invalid_parameters, "Horizontal cut is outside the elevation range");
    }

    if (parameters.far_field.size() > max_field_samples || parameters.near_field.size() > max_field_samples)
    {
        fail(SolverErrorCode::invalid_parameters, "Too many field samples");
    }

    for (const auto& direction : parameters.far_field)
    {
        if (!std::isfinite(direction.zenith_deg) || direction.zenith_deg < 0 || direction.zenith_deg > 180 ||
            !std::isfinite(direction.azimuth_deg) || direction.azimuth_deg < 0 || direction.azimuth_deg > 360)
        {
            fail(SolverErrorCode::invalid_parameters, "Field direction is outside the zenith/azimuth range");
        }
    }

    for (const auto& sample : parameters.near_field)
    {
        if (!std::isfinite(sample.power_w) || sample.power_w <= 0 ||
            !std::all_of(sample.position_m.begin(), sample.position_m.end(), [](double value)
        {
            return std::isfinite(value);
        }))
        {
            fail(SolverErrorCode::invalid_parameters, "Near field requires finite coordinates and positive power");
        }
    }
}

void set_environment(legacy::ENVDEF& env, const Environment& environment)
{
    env = {};
    env.type = environment.type;
    env.antheight = environment.height_m;
    env.WireRoss = environment.wire_loss;
    env.RO = environment.reference_resistance_ohm;
    env.JXO = environment.reference_reactance_ohm;
    env.fbr = environment.back_azimuth_deg | (environment.back_elevation_deg << 16);
    env.mmax = static_cast<int>(environment.media.size());
    env.mtype = environment.medium_type;
    env.gscrcnt = environment.radial_count;
    env.gscrr = environment.radial_radius_m;
    env.pmax = environment.pulse_limit;

    for (std::size_t i = 0; i < environment.media.size(); ++i)
    {
        const auto& medium = environment.media[i];
        env.rel[i] = medium.relative_permittivity;
        env.cond[i] = medium.conductivity_s_per_m;
        env.intval[i] = medium.boundary_m;
        env.height[i] = medium.height_m;
    }
}

std::string prepare_position(std::string_view position, int offset)
{
    try
    {
        return antenna_stack_detail::offset_position(position, offset);
    }
    catch (const std::invalid_argument& error)
    {
        fail(SolverErrorCode::preparation_failed, error.what());
    }
}

void prepare_profile(legacy::PDEF& destination, const CompositeWire& profile)
{
    destination.Type = profile.type;
    destination.RR = profile.reference_radius_m;

    for (std::size_t index = 0; index < profile.sections.size(); ++index)
    {
        destination.L[index] = profile.sections[index].length_m;
        destination.R[index] = profile.sections[index].radius_m;
    }
}

void prepare_antenna(legacy::ANTDEF& antenna, const AntennaModel& model, double frequency)
{
    antenna.fq = model.frequency_mhz;
    antenna.cfq = frequency;
    antenna.DM1 = model.segmentation.dm1;
    antenna.DM2 = model.segmentation.dm2;
    antenna.EC = model.segmentation.end_count;
    antenna.SC = model.segmentation.growth;
    antenna.lenb = model.loads_enabled;
    antenna.cauto = model.automatic_source_voltage;

    const auto& stack = model.stack;
    const int copies = stack.horizontal_count * stack.vertical_count;
    antenna_stack_detail::visit_copies(stack, [&](double y, double z)
    {
        const int offset = antenna.wmax;

        for (const auto& wire : model.wires)
        {
            const auto shifted = antenna_stack_detail::translate_wire(wire, y, z);
            auto& dest = antenna.wdef[static_cast<std::size_t>(antenna.wmax++)];
            dest = {shifted.x1_m, shifted.y1_m, shifted.z1_m,
                    shifted.x2_m, shifted.y2_m, shifted.z2_m, shifted.radius_m, shifted.segmentation};

            if (wire.radius_m != 0 && model.environment.type &&
                std::min(dest.Z1, dest.Z2) + model.environment.height_m < 0)
            {
                fail(SolverErrorCode::preparation_failed, "A wire is below the ground plane");
            }
        }

        for (const auto& source : model.sources)
        {
            auto& dest = antenna.cdef[static_cast<std::size_t>(antenna.cmax++)];
            dest.PLUS = prepare_position(source.position, offset);
            dest.DEG = source.phase_deg;
            // cauto controls the original editor. Loading/solving .maa
            // retains its explicit voltages before stack division.
            dest.EV = source.voltage / copies;
        }

        if (!model.loads_enabled)
            return;

        for (const auto& load : model.loads)
        {
            auto& dest = antenna.ldef[static_cast<std::size_t>(antenna.lmax++)];
            dest.PLUS = prepare_position(load.position, offset);
            dest.TYPE = load.type;
            dest.SN = static_cast<int>(load.coefficient_count);
            std::copy(load.a.begin(), load.a.end(), dest.A.begin());
            std::copy(load.b.begin(), load.b.end(), dest.B.begin());
        }
    });

    for (const auto& profile : model.composite_wires)
        prepare_profile(antenna.pdef[static_cast<std::size_t>(antenna.pmax++)], profile);
}

float usable_scalar(float value)
{
    if (!std::isfinite(value) || value == legacy::NULLF)
    {
        fail(SolverErrorCode::numerical_failure, "MININEC did not produce a finite result");
    }

    return value;
}

CalculationResult collect_result(legacy::MininecCalculation& calculation, double frequency)
{
    auto& result = calculation.res;
    const auto& summary = *result.GetResP();
    CalculationResult output;
    output.frequency_mhz = frequency;
    output.resistance_ohm = usable_scalar(summary.R);
    output.reactance_ohm = usable_scalar(summary.JX);
    output.swr = usable_scalar(summary.SWR);
    output.gain_dbi = usable_scalar(summary.GAIN);
    output.front_to_back_db = usable_scalar(summary.FB);
    output.elevation_deg = usable_scalar(summary.ELV);
    output.pattern_step_deg = result.PtnF;
    output.horizontal_elevation_deg = result.ElvHPtn;
    output.accepted_power_w = calculation.GetAcceptedPower();

    if (!std::isfinite(output.accepted_power_w) || output.accepted_power_w <= 0)
    {
        fail(SolverErrorCode::numerical_failure, "MININEC accepted power is not positive and finite");
    }

    for (std::size_t i = 0; i < result.PtnH.size(); ++i)
    {
        const auto& horizontal = result.PtnH[i];
        const auto& vertical = result.PtnV[i];
        output.horizontal_pattern[i].assign(horizontal.begin(), horizontal.begin() + 360 / result.PtnF);
        output.vertical_pattern[i].assign(vertical.begin(), vertical.begin() + 180 / result.PtnF + 1);

        for (float value : output.horizontal_pattern[i])
            usable_scalar(value);

        for (float value : output.vertical_pattern[i])
            usable_scalar(value);
    }

    const int pulses = calculation.GetPlusMax();
    const auto pulse_count = static_cast<std::size_t>(pulses);
    output.pulses.reserve(pulse_count);
    output.current_magnitudes.reserve(pulse_count);

    for (int pulse = 1; pulse <= pulses; ++pulse)
    {
        const auto current = calculation.PulseCurrent(pulse);
        const auto magnitude = static_cast<float>(std::abs(current));
        output.current_magnitudes.push_back(usable_scalar(magnitude));
        output.pulses.push_back({calculation.PulseWire(pulse) + 1, calculation.PulsePosition(pulse), current});
    }

    const auto display_currents = result.display_currents().first(pulse_count);
    output.signed_current_magnitudes.assign(display_currents.begin(), display_currents.end());
    return output;
}

} // namespace

std::vector<Wire> preview_composite_wire(const Wire& wire, const CompositeWire& profile,
                                         const Segmentation& segmentation, double frequency_mhz)
{
    if (!std::isfinite(profile.reference_radius_m) || profile.reference_radius_m >= 0 ||
        profile.sections.empty() || profile.sections.size() > max_composite_sections)
        throw std::invalid_argument("A profile requires a negative reference and 1 to 10 sections.");

    if (std::ranges::any_of(profile.sections, [](const CompositeSection& section)
    {
        return !std::isfinite(section.length_m) || section.length_m <= 0 ||
            !std::isfinite(section.radius_m) || section.radius_m <= 0;
    }))
        throw std::invalid_argument("Section lengths and radii must be positive and finite.");

    if (!std::isfinite(frequency_mhz) || frequency_mhz < 0)
        throw std::invalid_argument("Preview frequency must be finite and nonnegative.");

    auto antenna = std::make_unique<legacy::ANTDEF>();
    antenna->RMD = frequency_mhz == 0 ? 1.0 : 299.8 / frequency_mhz;
    antenna->DM1 = segmentation.dm1;
    antenna->DM2 = segmentation.dm2;
    antenna->EC = segmentation.end_count;
    antenna->SC = segmentation.growth;
    legacy::PDEF definition{};
    prepare_profile(definition, profile);
    legacy::WDEF base{wire.x1_m, wire.y1_m, wire.z1_m, wire.x2_m, wire.y2_m, wire.z2_m,
                      profile.reference_radius_m, wire.segmentation};
    std::array<legacy::WDEF, legacy::composite_wire_capacity> expanded{};
    std::size_t count = 0;

    try
    {
        count = legacy::CombWire(expanded, *antenna, definition, base);
    }
    catch (const legacy::GeometryError& error)
    {
        throw std::invalid_argument(error.what());
    }

    const auto parts = std::span{expanded}.first(count);
    std::vector<Wire> result;
    result.reserve(parts.size());

    for (const auto& part : parts)
    {
        result.push_back({part.X1, part.Y1, part.Z1, part.X2, part.Y2, part.Z2, part.R, part.SEG});
    }

    return result;
}

CalculationResult solver_detail::calculate_antenna(const AntennaModel& input_model,
    const CalculationParameters& input_parameters, const CalculationCallbacks& callbacks,
    std::string_view current_position, double& current_amperes)
{
    if (calculating)
        fail(SolverErrorCode::reentrant_call, "MININEC cannot be called from its own callback");
    CalculationGuard guard;
    check_cancelled(callbacks);
    validate_parameters(input_model, input_parameters);

    if (!current_position.empty() && !is_valid_position(current_position, input_model.wires.size()))
        fail(SolverErrorCode::invalid_parameters, "Current position must identify a pulse");

    // Observers may edit the caller's inputs. The solve and its cache key must
    // use the same validated values, including the grid and saved solution.
    auto model = input_model;
    const auto parameters = input_parameters;
    const std::string current_text{current_position};

    double frequency = parameters.frequency_mhz == 0 ? model.frequency_mhz : parameters.frequency_mhz;

    if (frequency == 0)
        frequency = 299.8;

    if (!std::isfinite(299.8 / frequency) || 299.8 / frequency == 0)
    {
        fail(SolverErrorCode::invalid_parameters, "Frequency is outside the wavelength range");
    }

    if (callbacks.progress)
        callbacks.progress(CalculationStage::preparing);
    check_cancelled(callbacks);

    CalculationResult output;
    double measured_current = 0.0;
    const auto& saved = parameters.far_field_solution;
    const bool reuse = saved && !parameters.far_field.empty() && parameters.near_field.empty() &&
        current_text.empty() && saved->result.frequency_mhz == frequency &&
        saved->result.pattern_step_deg == parameters.pattern_step_deg &&
        saved->fix_free_space_elevation == parameters.fix_free_space_elevation &&
        saved->horizontal_elevation_deg == parameters.horizontal_elevation_deg && saved->model == model;

    std::shared_ptr<const legacy::FarField> field;
    if (reuse)
    {
        if (callbacks.progress)
            callbacks.progress(CalculationStage::solving);
        check_cancelled(callbacks);
        output = saved->result;
        output.far_field_solution = saved;
        field = saved->field;
    }
    else
    {
        std::lock_guard lock(solver_mutex);
        check_cancelled(callbacks);
        auto antenna = std::make_unique<legacy::ANTDEF>();
        prepare_antenna(*antenna, model, frequency);
        std::string last_message;
        std::unique_ptr<legacy::MininecCalculation> state;

        try
        {
            state = std::make_unique<legacy::MininecCalculation>();
            set_environment(state->env, model.environment);

            if (state->InitNEC(state->env.pmax) != state->env.pmax)
            {
                fail(SolverErrorCode::insufficient_memory, "Could not allocate MININEC buffers for the requested pulse limit");
            }
        }
        catch (const std::bad_alloc&)
        {
            fail(SolverErrorCode::insufficient_memory, "Could not allocate MININEC buffers");
        }

        auto& calculation = *state;
        calculation.exeenv.FixFreeAngle = parameters.fix_free_space_elevation;
        calculation.exeenv.CalcLog = true;
        calculation.exeenv.log = [&](std::string_view message)
        {
            last_message = message;

            if (callbacks.log)
                callbacks.log(message);
        };

        try
        {
            if (!calculation.InitAntData(antenna.get()))
            {
                fail(SolverErrorCode::preparation_failed, last_message.empty() ? "MININEC geometry preparation failed" : last_message);
            }

            std::optional<std::size_t> current_index;

            if (!current_text.empty())
            {
                const int current_pulse = legacy::Str2PlusNo(antenna.get(), current_text);

                if (current_pulse <= 0 || current_pulse > calculation.GetPlusMax())
                    fail(SolverErrorCode::preparation_failed, "Current position cannot be resolved to a MININEC pulse");

                current_index = static_cast<std::size_t>(current_pulse - 1);
            }

            check_cancelled(callbacks);

            if (callbacks.progress)
                callbacks.progress(CalculationStage::solving);
            check_cancelled(callbacks);

            calculation.CalCurrent(parameters.pattern_step_deg, callbacks.stop_token);
            check_cancelled(callbacks);

            if (parameters.horizontal_elevation_deg)
            {
                calculation.res.ElvHPtn = static_cast<float>(*parameters.horizontal_elevation_deg);
                calculation.CalcNewPtn();
                check_cancelled(callbacks);
            }

            output = collect_result(calculation, frequency);

            if (current_index)
            {
                const auto current = output.signed_current_magnitudes[*current_index];
                measured_current = std::abs(usable_scalar(current));
            }

            field = calculation.far_field();

            // Snapshot the solved antenna before adding samples from this request.
            if (parameters.retain_far_field_solution)
            {
                output.far_field_solution = std::make_shared<FarFieldSolution>(FarFieldSolution{
                    std::move(model), parameters.fix_free_space_elevation, parameters.horizontal_elevation_deg, output, field});
            }

            output.near_field.reserve(parameters.near_field.size());

            for (const auto& sample : parameters.near_field)
            {
                check_cancelled(callbacks);
                const auto& p = sample.position_m;
                output.near_field.push_back(calculation.GetNearField(sample.magnetic, p[0], p[1], p[2], sample.power_w));
            }
        }
        catch (const legacy::GeometryError& error)
        {
            fail(SolverErrorCode::preparation_failed, error.what());
        }
        catch (const legacy::NumericalError& error)
        {
            fail(SolverErrorCode::numerical_failure, error.what());
        }
    }

    // Only the immutable field solution survives the solver lock.
    check_cancelled(callbacks);
    if (!parameters.far_field.empty())
    {
        output.far_field_dbi.resize(parameters.far_field.size());
        try
        {
            field->sample(parameters.far_field, output.far_field_dbi, callbacks.stop_token);
        }
        catch (const legacy::NumericalError& error)
        {
            fail(SolverErrorCode::numerical_failure, error.what());
        }
    }

    check_cancelled(callbacks);
    if (callbacks.progress)
        callbacks.progress(CalculationStage::complete);
    check_cancelled(callbacks);
    current_amperes = measured_current;
    return output;
}

CalculationResult calculate_antenna(const AntennaModel& model, const CalculationParameters& parameters,
                                    const CalculationCallbacks& callbacks)
{
    double unused_current = 0.0;
    return solver_detail::calculate_antenna(model, parameters, callbacks, {}, unused_current);
}

} // namespace qmmana

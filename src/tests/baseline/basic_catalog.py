"""Read the captured MMANA-GAL Basic catalog and compare solver results."""

import math
import re
import struct


# Absolute and relative tolerances from reference_protocol.txt. The frequency
# is stored as float32 in Basic, so allow for its representation at VHF/UHF.
SCALAR_TOLERANCES = {
    "resistance_ohm": (0.02, 0.0005),
    "reactance_ohm": (0.02, 0.0005),
    "swr": (0.005, 0.0005),
    "gain_dbi": (0.02, 0),
    "front_to_back_db": (0.05, 0),
}
CUT_TOLERANCE_DBI = 0.03
CUT_ANGLE_TOLERANCE_DEG = 1e-6
PEAK_TOLERANCE_TENTHS = 2
MISSING = 1.2345e-37


def require(condition, message):
    if not condition:
        raise ValueError(message)


def finite(value):
    return type(value) in (int, float) and math.isfinite(value)


def read_basic_export(data, pulse_count):
    require(data.startswith(b"MMANA Res4.00"), "unknown Basic MAB header")
    frequency = struct.unpack_from("<d", data, 0x95)[0]
    blocks = []
    for match in re.finditer(re.escape(struct.pack("<f", frequency)), data):
        offset = match.start() - 8
        if offset < 132 or offset + 92 > len(data):
            continue
        environment = struct.unpack_from("<i", data, offset)[0]
        present = struct.unpack_from("<i", data, offset - 132)[0]
        step, shape = struct.unpack_from("<2i", data, offset + 60)
        if environment in (0, 1, 2) and present == 1 and (step, shape) in ((1, 360), (2, 180)):
            blocks.append((offset, step))
    require(len(blocks) == 1, f"expected one Basic result block, found {len(blocks)}")
    offset, step = blocks[0]
    _, _, frequency, resistance, reactance, swr, gain, fb, elevation = struct.unpack_from(
        "<i8f", data, offset)

    vertical_count, horizontal_count = 180 // step + 1, 360 // step
    vertical_start = offset + 92
    horizontal_start = vertical_start + 12 * vertical_count
    currents_start = horizontal_start + 12 * horizontal_count
    current_count = struct.unpack_from("<I", data, currents_start)[0]
    require(current_count > 0 and 0 <= pulse_count - current_count <= 2,
            f"unexpected Basic current count {current_count} for {pulse_count} pulses")

    # The actual horizontal cut angle precedes a marker and the complex-current
    # footer of the Res4.00 export. ELV in the summary is the vertical peak.
    angle_offset = len(data) - 8 * pulse_count - 588
    require(angle_offset >= currents_start + 4 * (current_count + 1),
            "missing Basic horizontal cut angle")
    horizontal_elevation, marker, count = struct.unpack_from("<fII", data, angle_offset)
    require(marker == 999 and count == pulse_count and -90 <= horizontal_elevation <= 90,
            "invalid Basic horizontal cut angle record")
    summary = {
        "frequency_mhz": frequency,
        "resistance_ohm": resistance,
        "reactance_ohm": reactance,
        "swr": swr,
        "gain_dbi": gain,
        "front_to_back_db": fb,
        "elevation_deg": elevation,
        "horizontal_elevation_deg": horizontal_elevation,
        "pulse_count": pulse_count,
        "pattern_step_deg": step,
    }
    for field, value in summary.items():
        require(finite(value) and not math.isclose(value, MISSING, rel_tol=1e-5),
                f"missing or nonfinite Basic {field}")
    cuts = {}
    for axis, start, size in (("vertical", vertical_start, vertical_count),
                              ("horizontal", horizontal_start, horizontal_count)):
        total = struct.unpack_from(f"<{size}f", data, start + 8 * size)
        require(all(map(finite, total)), f"nonfinite Basic {axis} cut")
        cuts[axis] = total
    return summary, cuts


def check_summary(expected, actual):
    frequency = actual.get("frequency_mhz")
    require(finite(frequency) and math.isclose(frequency, expected["frequency_mhz"],
                                              rel_tol=1e-7, abs_tol=1e-6),
            f"frequency_mhz: {frequency!r}, Basic {expected['frequency_mhz']:.9g}")
    for field, (absolute, relative) in SCALAR_TOLERANCES.items():
        value, reference = actual.get(field), expected[field]
        limit = absolute + relative * abs(reference)
        require(finite(value) and abs(value - reference) <= limit,
                f"{field}: {value!r}, Basic {reference:.9g}, tolerance {limit:.6g}")
    for field in ("pulse_count", "pattern_step_deg"):
        value = actual.get(field)
        require(type(value) is int and value == expected[field],
                f"{field}: {value!r}, Basic {expected[field]}")


def total_pattern(result, axis, size):
    patterns = result.get(f"{axis}_pattern_dbi")
    require(isinstance(patterns, list) and len(patterns) == 3,
            f"{axis} cut: expected three polarizations")
    total = patterns[2]
    require(isinstance(total, list) and len(total) == size and all(map(finite, total)),
            f"{axis} cut: expected {size} finite total-gain samples")
    return total


def check_cut(reference, candidate, axis):
    floor = max(max(reference), max(candidate)) - 40
    error, index = max((abs(a - b), i) for i, (a, b) in enumerate(zip(reference, candidate))
                       if max(a, b) >= floor)
    require(error <= CUT_TOLERANCE_DBI,
            f"{axis} cut sample {index}: delta {error:.6g} dBi, tolerance {CUT_TOLERANCE_DBI} dBi")


def checked_elevation(result, field, lower_bound):
    angle = result.get(field)
    require(finite(angle) and lower_bound <= angle <= 90, f"{field}: invalid angle {angle!r}")
    return angle


def same_cut_angle(reference, candidate):
    return math.isclose(reference, candidate, rel_tol=0, abs_tol=CUT_ANGLE_TOLERANCE_DEG)


def check_peak_directions(samples, reference_angle, candidate_angle, vertical_peak):
    require(isinstance(samples, list) and len(samples) == 4, "expected four peak direction samples")
    require(all(isinstance(point, list) and len(point) == 3 and finite(point[2]) for point in samples),
            "invalid peak direction gain")
    # Allow one float32 spacing at the stored vertical maximum. Both reported
    # elevations must belong to peaks of that height in either half of the cut.
    _, exponent = math.frexp(vertical_peak)
    resolution = math.ldexp(1, max(exponent - 24, -149)) if vertical_peak else math.ldexp(1, -149)
    reference_gain = max(samples[0][2], samples[1][2])
    candidate_gain = max(samples[2][2], samples[3][2])
    loss = vertical_peak - min(reference_gain, candidate_gain)
    require(loss <= resolution,
            f"vertical peak: Basic {reference_angle:.1f}°, qMMANA {candidate_angle:.1f}°, "
            f"the weaker direction is {loss:.6g} dBi below the qMMANA peak")

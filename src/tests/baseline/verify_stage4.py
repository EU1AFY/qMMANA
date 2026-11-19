"""Check the public CLI against committed qMMANA calculation snapshots."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys


BASELINE = Path(__file__).resolve().with_name("stage4_source_derived.json")
CURRENT_RESULTS = BASELINE.with_name("basic_wavelength_source_derived.json")

# Absolute and relative tolerances from reference_protocol.txt, with no text
# quantization. Accepted power uses the same relative tolerance as currents.
SCALAR_TOLERANCES = {
    "frequency_mhz": (1e-6, 0),
    "resistance_ohm": (0.02, 5e-4),
    "reactance_ohm": (0.02, 5e-4),
    "swr": (0.005, 5e-4),
    "gain_dbi": (0.02, 0),
    "front_to_back_db": (0.05, 0),
    "elevation_deg": (0.2, 0),
    "horizontal_elevation_deg": (0.2, 0),
    "accepted_power_w": (1e-8, 5e-4),
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def apply_current_results(snapshot):
    overlay = json.loads(CURRENT_RESULTS.read_text(encoding="utf-8"))
    require(overlay["schema_version"] == 1, "unsupported current snapshot schema")
    require(overlay["base_snapshot"] == BASELINE.name, "current snapshot names a different base")
    require(overlay["command_options"] == snapshot["parameters"]["command_options"],
            "current snapshot uses different solver options")

    cases = {case["case_id"]: case for case in snapshot["results"]}
    require(overlay["results"].keys() == cases.keys(), "current snapshot must cover all antenna cases")
    for case_id, updated in overlay["results"].items():
        case = cases[case_id]
        require(updated["model_sha256"] == case["model_sha256"], f"input hash changed for {case_id}")
        require(updated["result"].keys() == case["result"].keys(), f"result fields changed for {case_id}")
        case["result"] = updated["result"]


def compare(actual, expected, tolerance, field):
    if isinstance(expected, list):
        require(isinstance(actual, list) and len(actual) == len(expected),
                f"{field}: unexpected array size")
        for index, (value, reference) in enumerate(zip(actual, expected)):
            compare(value, reference, tolerance, f"{field}[{index}]")
        return

    absolute, relative = tolerance
    limit = 0 if expected == -999 else absolute + relative * abs(expected)
    require(type(actual) in (int, float) and math.isfinite(actual)
            and abs(actual - expected) <= limit,
            f"{field}: {actual!r}, expected {expected} (tolerance {limit})")


def finite_array(values, size, field):
    require(isinstance(values, list) and len(values) == size, f"{field}: expected {size} values")
    require(all(type(value) in (int, float) and math.isfinite(value) for value in values),
            f"{field}: expected finite numbers")


def compare_d01_near_e(actual, expected, tolerance):
    require(isinstance(actual, list) and len(actual) == 3, "near E: expected three components")
    absolute, relative = tolerance
    # The centered Y-directed dipole has zero Ex and Ez in the plane y=0.
    for axis, pair, reference in zip("xyz", actual, (0j, complex(*expected[1]), 0j)):
        field = f"near E{axis}"
        finite_array(pair, 2, field)
        value = complex(*pair)
        limit = absolute + relative * abs(reference)
        require(abs(value - reference) <= limit,
                f"{field}: {value!r}, expected {reference!r} (tolerance {limit})")


def run_solver(executable, model, options):
    return subprocess.run([executable, "--solve", model, *options],
                          capture_output=True, text=True, encoding="utf-8",
                          errors="replace", timeout=30)


def verify_case(executable, parameters, case):
    model = (BASELINE.parent / case["model"]).resolve()
    expected = case["result"]
    # Checkouts may choose CRLF for these line-oriented inputs.
    contents = model.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(contents).hexdigest() == case["model_sha256"],
            f"input SHA-256 mismatch for {model.name}")
    options = parameters["command_options"].split()
    if "near_field" in expected:
        grid = parameters["near_field_for_D01_and_M02"]
        point = [str(value) for value in (*grid["position_m"], grid["accepted_power_w"])]
        options += ["--near-e", *point, "--near-h", *point]

    result = run_solver(executable, model, options)
    require(result.returncode == 0, f"CLI exited with {result.returncode}: {result.stderr.strip()}")
    actual = json.loads(result.stdout)
    for field, tolerance in SCALAR_TOLERANCES.items():
        compare(actual[field], expected[field], tolerance, field)
    for field in ("pulse_count", "pattern_step_deg"):
        require(type(actual[field]) is int, f"{field}: expected an integer")
        compare(actual[field], expected[field], (0, 0), field)
    compare(actual["far_field_dbi"], expected["far_field_dbi"], (0.03, 0), "far_field_dbi")
    if "near_field" in expected:
        require(isinstance(actual["near_field"], list) and len(actual["near_field"]) == 2,
                "near_field: expected E and H samples")
        electric = actual["near_field"][0]
        reference_electric = expected["near_field"][0]
        electric_tolerance = (1e-6, 0.001)
        if case["case_id"] == "D01" and grid["position_m"][1] == 0:
            compare_d01_near_e(electric, reference_electric, electric_tolerance)
        else:
            compare(electric, reference_electric, electric_tolerance, "near E")
        compare(actual["near_field"][1], expected["near_field"][1], (1e-9, 0.001), "near H")

    # The committed snapshot records pulse counts and selected field samples.
    # Also validate the shape and finite values of the full CLI exports.
    require(len(actual["currents"]) == expected["pulse_count"], "currents: unexpected pulse count")
    for index, pulse in enumerate(actual["currents"]):
        require(type(pulse["wire"]) is int and pulse["wire"] > 0, f"pulse {index}: invalid wire")
        finite_array(pulse["position_m"], 3, f"pulse {index} position_m")
        finite_array(pulse["amperes"], 2, f"pulse {index} amperes")
    step = expected["pattern_step_deg"]
    for field, size in (("horizontal_pattern_dbi", 360 // step), ("vertical_pattern_dbi", 180 // step + 1)):
        require(len(actual[field]) == 3, f"{field}: expected three polarizations")
        for index, pattern in enumerate(actual[field]):
            finite_array(pattern, size, f"{field}[{index}]")

    if case["case_id"] == "D01":
        repeated = run_solver(executable, model, options)
        require(repeated.returncode == 0, f"D01 repeat failed: {repeated.stderr.strip()}")
        require(json.loads(repeated.stdout) == actual, "D01 changed across two fresh processes")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, help="Path to the built qmmana_cli executable")
    executable = parser.parse_args().executable.resolve()
    snapshot = json.loads(BASELINE.read_text(encoding="utf-8"))
    cases = snapshot["results"]
    require(len(cases) == 16, "expected 16 committed antenna cases")
    apply_current_results(snapshot)
    failures = 0
    for case in cases:
        try:
            verify_case(executable, snapshot["parameters"], case)
            print(f"PASS {case['case_id']}")
        except (KeyError, TypeError, ValueError, OSError, subprocess.TimeoutExpired) as error:
            print(f"FAIL {case['case_id']}: {error}", file=sys.stderr)
            failures += 1

    try:
        model = (BASELINE.parent / "../fixtures/invalid/zero_length_wire.maa").resolve()
        result = run_solver(executable, model, [])
        require(result.returncode == 2 and not result.stdout.strip() and result.stderr.strip(),
                f"expected invalid geometry with no result, got exit {result.returncode}: {result.stderr.strip()}")
        print("PASS V01")
    except (ValueError, OSError, subprocess.TimeoutExpired) as error:
        print(f"FAIL V01: {error}", file=sys.stderr)
        failures += 1

    print(f"{len(cases) + 1 - failures}/{len(cases) + 1} CLI cases passed (including D01 repeat and V01)")
    return int(failures != 0)


if __name__ == "__main__":
    sys.exit(main())

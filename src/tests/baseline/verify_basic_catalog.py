"""Run the current qMMANA CLI against the captured MMANA-GAL Basic catalog."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
from zipfile import BadZipFile, ZipFile

from basic_catalog import (
    PEAK_TOLERANCE_TENTHS,
    check_cut,
    check_peak_directions,
    check_summary,
    checked_elevation,
    read_basic_export,
    require,
    same_cut_angle,
    total_pattern,
)


CAPTURE = Path(__file__).resolve().parent / "captured/mmana_gal_basic/3.5.3.82/2026-11-25"
JOBS = 4


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def verify_model(path, expected_hash):
    data = path.read_bytes()
    if sha256(data) != expected_hash:
        # The original Basic capture used CRLF. Git may check out the same
        # line-oriented inputs with LF on other machines.
        windows_lines = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        require(sha256(windows_lines) == expected_hash, f"model SHA-256 mismatch: {path}")


def load_catalog(antenna_root):
    cases = read_json(CAPTURE / "manifest.json")
    metadata = read_json(CAPTURE / "metadata.json")
    require(metadata["schema_version"] == 1, "unsupported Basic catalog metadata")
    require(len(cases) == metadata["case_count"] and len({case["id"] for case in cases}) == len(cases),
            "unexpected Basic catalog case inventory")

    for name, digest in metadata["impedance_tables"].items():
        table = antenna_root / name
        require(sha256(table.read_bytes().replace(b"\r\n", b"\n")) == digest,
                f"impedance table SHA-256 mismatch: {name}")

    archive_path = CAPTURE / "basic-results.zip"
    require(sha256(archive_path.read_bytes()) == metadata["basic_archive_sha256"],
            "Basic export archive SHA-256 mismatch")
    catalog = []
    with ZipFile(archive_path) as archive:
        for case in cases:
            key, model = case["id"], case["path"]
            verify_model(antenna_root / model, case["sha256"])
            try:
                captured = json.loads(archive.read(f"{key}.json"))
                require(captured["status"] == "ok", "unsuccessful Basic capture")
                pulse_count = captured["pulse_count"]
                require(type(pulse_count) is int and pulse_count > 0, "invalid Basic pulse count")
                reference, cuts = read_basic_export(archive.read(f"{key}.mab"), pulse_count)
            except (ValueError, KeyError, struct.error, BadZipFile) as error:
                raise ValueError(f"{key} {model}: {error}") from error
            catalog.append((key, model, reference, cuts))
    return catalog


def run_solver(executable, antenna_root, model, reference, extra):
    pulse_limit = 8192 if reference["pulse_count"] > 1280 else 1280
    command = [executable, "--solve", model, "--ground-medium", "13", "0.005",
               "--pattern-step", str(reference["pattern_step_deg"]), "--pattern",
               "--pulse-limit", str(pulse_limit), *extra]
    result = subprocess.run(command, cwd=antenna_root, capture_output=True, text=True,
                            encoding="utf-8", errors="replace", timeout=240)
    require(result.returncode == 0, f"CLI exit {result.returncode}: {result.stderr.strip()}")
    return json.loads(result.stdout)


def verify_case(reference, cuts, solve):
    native = solve([])
    check_summary(reference, native)
    vertical = total_pattern(native, "vertical", len(cuts["vertical"]))
    check_cut(cuts["vertical"], vertical, "vertical")

    basic_plane = reference["horizontal_elevation_deg"]
    native_plane = checked_elevation(native, "horizontal_elevation_deg", -90)
    repeat_cut = not same_cut_angle(basic_plane, native_plane)
    basic_peak = reference["elevation_deg"]
    native_peak = checked_elevation(native, "elevation_deg", 0)
    # The solver reports float32 values on a 0.1° grid.
    check_peak = abs(round(basic_peak * 10) - round(native_peak * 10)) > PEAK_TOLERANCE_TENTHS
    extra = ["--elevation", str(basic_plane)] if repeat_cut else []
    if check_peak:
        for angle in (basic_peak, native_peak):
            zenith = str(90 - angle)
            extra.extend(("--far", zenith, "0", "--far", zenith, "180"))

    repeat = solve(extra) if extra else native
    horizontal = repeat if repeat_cut else native
    require(same_cut_angle(basic_plane, checked_elevation(horizontal, "horizontal_elevation_deg", -90)),
            f"horizontal cut: expected elevation {basic_plane:.9g}°")
    check_cut(cuts["horizontal"], total_pattern(horizontal, "horizontal", len(cuts["horizontal"])),
              "horizontal")
    if check_peak:
        check_peak_directions(repeat.get("far_field_dbi"), basic_peak, native_peak, max(vertical))
    return repeat_cut, check_peak


def run_case(executable, antenna_root, model, reference, cuts):
    def solve(extra):
        return run_solver(executable, antenna_root, model, reference, extra)

    return verify_case(reference, cuts, solve)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--antenna-root", type=Path, required=True)
    parser.add_argument("--skip-missing-root", action="store_true",
                        help="Return CTest skip code 77 if the external ANT directory is absent.")
    args = parser.parse_args()
    executable = args.cli.resolve()
    antenna_root = args.antenna_root.resolve()
    try:
        require(executable.is_file(), f"qMMANA CLI not found: {executable}")
        if args.skip_missing_root and not antenna_root.exists():
            print(f"Basic catalog skipped: external ANT directory not found: {antenna_root}")
            return 77
        catalog = load_catalog(antenna_root)
    except (ValueError, KeyError, OSError, BadZipFile) as error:
        print(f"Basic catalog: {error}", file=sys.stderr)
        return 1

    failed = aligned = equivalent_peaks = 0
    with ThreadPoolExecutor(max_workers=JOBS) as executor:
        jobs = [(key, model, executor.submit(run_case, executable, antenna_root, model, reference, cuts))
                for key, model, reference, cuts in catalog]
        for key, model, job in jobs:
            try:
                repeated, checked_peak = job.result()
                aligned += repeated
                equivalent_peaks += checked_peak
            except (ValueError, OSError, subprocess.TimeoutExpired) as error:
                failed += 1
                print(f"FAIL {key} {model}: {error}", file=sys.stderr)
    print(f"Basic catalog: {len(catalog) - failed}/{len(catalog)} matched, "
          f"{aligned} horizontal cuts repeated at the Basic elevation, "
          f"{equivalent_peaks} peak differences above 0.2° with equivalent gain")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())

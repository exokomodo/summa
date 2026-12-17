#!/usr/bin/env python3
"""Side-by-side benchmark runner comparing summa/scheme against Chez Scheme."""

from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import shutil
import statistics
import subprocess
import sys
import tempfile
import time


DEFAULT_SUMMA_BIN = Path("./bazel-bin/benchmarks/scheme")
DEFAULT_CHEZ_CANDIDATES = (
    "/opt/homebrew/bin/chez",
    "chez",
    "scheme",
    "chezscheme",
)


def find_summa_bin(explicit: str | None, no_build: bool) -> Path:
    if explicit is not None:
        path = Path(explicit)
        if not path.is_file():
            raise SystemExit(f"error: --summa-bin not found: {path}")
        return path

    if not DEFAULT_SUMMA_BIN.is_file():
        if no_build:
            raise SystemExit(
                f"error: {DEFAULT_SUMMA_BIN} not found and --no-build was specified"
            )
        print(
            "Building //benchmarks:scheme with --config=release...",
            file=sys.stderr,
        )
        subprocess.run(
            ["bazel", "build", "--config=release", "//benchmarks:scheme"],
            check=True,
        )

    if not DEFAULT_SUMMA_BIN.is_file():
        raise SystemExit(f"error: built binary missing at {DEFAULT_SUMMA_BIN}")
    return DEFAULT_SUMMA_BIN


def find_chez_bin(explicit: str | None) -> tuple[str, str]:
    candidates = [explicit] if explicit is not None else list(DEFAULT_CHEZ_CANDIDATES)
    for cand in candidates:
        resolved = shutil.which(cand) if not os.path.isabs(cand) else cand
        if not resolved or not os.path.isfile(resolved):
            continue
        try:
            proc = subprocess.run(
                [resolved, "--version"],
                capture_output=True,
                text=True,
                check=True,
            )
        except (OSError, subprocess.CalledProcessError):
            continue
        version = (proc.stdout or proc.stderr).strip().splitlines()[0]
        return resolved, version
    raise SystemExit(
        "error: could not locate Chez Scheme binary (tried /opt/homebrew/bin/chez, chez, scheme, chezscheme)"
    )


def split_top_level_sexprs(src: str) -> list[str]:
    """Split Scheme source into top-level S-expression strings."""
    forms: list[str] = []
    n = len(src)
    i = 0

    def skip_ws_and_comments(pos: int) -> int:
        while pos < n:
            ch = src[pos]
            if ch.isspace():
                pos += 1
            elif ch == ";":
                while pos < n and src[pos] != "\n":
                    pos += 1
            elif src.startswith("#|", pos):
                depth = 1
                pos += 2
                while pos < n and depth > 0:
                    if src.startswith("#|", pos):
                        depth += 1
                        pos += 2
                    elif src.startswith("|#", pos):
                        depth -= 1
                        pos += 2
                    else:
                        pos += 1
            else:
                break
        return pos

    def consume_datum(pos: int) -> int:
        pos = skip_ws_and_comments(pos)
        while pos < n:
            if src.startswith(",@", pos):
                pos += 2
                pos = skip_ws_and_comments(pos)
            elif src[pos] in "'`,":
                pos += 1
                pos = skip_ws_and_comments(pos)
            else:
                break
        if pos >= n:
            return pos
        if src.startswith("#(", pos):
            pos += 1
        if src[pos] in "([":
            open_stack = [src[pos]]
            pos += 1
            while pos < n and open_stack:
                ch = src[pos]
                if ch == ";":
                    while pos < n and src[pos] != "\n":
                        pos += 1
                elif src.startswith("#|", pos):
                    pos = skip_ws_and_comments(pos)
                elif ch == '"':
                    pos += 1
                    while pos < n:
                        if src[pos] == "\\" and pos + 1 < n:
                            pos += 2
                        elif src[pos] == '"':
                            pos += 1
                            break
                        else:
                            pos += 1
                elif src.startswith("#\\", pos):
                    pos += 2
                    if pos < n:
                        pos += 1
                        while pos < n and src[pos].isalpha():
                            pos += 1
                elif ch in "([":
                    open_stack.append(ch)
                    pos += 1
                elif ch in ")]":
                    open_stack.pop()
                    pos += 1
                else:
                    pos += 1
            return pos
        if src[pos] == '"':
            pos += 1
            while pos < n:
                if src[pos] == "\\" and pos + 1 < n:
                    pos += 2
                elif src[pos] == '"':
                    pos += 1
                    break
                else:
                    pos += 1
            return pos
        if src.startswith("#\\", pos):
            pos += 2
            if pos < n:
                pos += 1
                while pos < n and src[pos].isalpha():
                    pos += 1
            return pos
        while pos < n and not src[pos].isspace() and src[pos] not in '()[]";':
            pos += 1
        return pos

    while True:
        i = skip_ws_and_comments(i)
        if i >= n:
            break
        end = consume_datum(i)
        token = src[i:end].strip()
        if token:
            forms.append(token)
        if end <= i:
            break
        i = end

    return forms


def run_summa_json(
    summa_bin: Path, suite: str, scale: int, repeat: int, jit: bool = False
) -> dict:
    cmd = [
        str(summa_bin),
        "--suite",
        suite,
        "--scale",
        str(scale),
        "--json",
        "-r",
        str(repeat),
    ]
    if jit:
        cmd.append("--jit")
    proc = subprocess.run(
        cmd,
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        raise SystemExit(
            f"error: {summa_bin} exited with {proc.returncode}:\n{proc.stderr}"
        )
    data = json.loads(proc.stdout)
    if not data.get("ndebug", False):
        print(
            "warning: summa binary was built without NDEBUG (not release config); "
            "run `bazel build --config=release //benchmarks:scheme` for headline numbers.",
            file=sys.stderr,
        )
    for case in data["cases"]:
        if case["net_allocs"] != 0:
            raise SystemExit(
                f"error: summa reported net_allocs={case['net_allocs']} on {case['name']}"
            )
    return data


def dump_summa_case(summa_bin: Path, name: str, scale: int) -> str:
    proc = subprocess.run(
        [
            str(summa_bin),
            "--dump-case",
            name,
            "--scale",
            str(scale),
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    return proc.stdout


def build_chez_script(
    setup_forms: list[str],
    final_form: str,
    repeat: int,
    min_sample_ms: float,
) -> str:
    setup_block = "\n".join(setup_forms)
    return f"""{setup_block}
(define (__summa_bench_thunk)
  {final_form})

(define (__summa_bench_measure __summa_bench_k)
  (let ((__summa_bench_t0 (current-time (quote time-monotonic))))
    (let __summa_bench_loop ((__summa_bench_i __summa_bench_k) (__summa_bench_last #f))
      (if (= __summa_bench_i 0)
          (let ((__summa_bench_t1 (current-time (quote time-monotonic))))
            (cons (+ (* (- (time-second __summa_bench_t1)
                           (time-second __summa_bench_t0))
                        1000.0)
                     (/ (- (time-nanosecond __summa_bench_t1)
                           (time-nanosecond __summa_bench_t0))
                        1000000.0))
                  __summa_bench_last))
          (__summa_bench_loop (- __summa_bench_i 1) (__summa_bench_thunk))))))

(let __summa_bench_cal ((__summa_bench_k 1))
  (let ((__summa_bench_r (__summa_bench_measure __summa_bench_k)))
    (if (or (>= (car __summa_bench_r) {min_sample_ms:.6f})
            (>= __summa_bench_k 1000000))
        (begin
          (__summa_bench_measure __summa_bench_k)
          (let __summa_bench_rep ((__summa_bench_n {repeat})
                                  (__summa_bench_best 1e30)
                                  (__summa_bench_res #f))
            (if (= __summa_bench_n 0)
                (begin
                  (display "SUMMA_CHEZ_BENCH ")
                  (display __summa_bench_k)
                  (display " ")
                  (display __summa_bench_best)
                  (display " ")
                  (display (/ __summa_bench_best __summa_bench_k))
                  (display " ")
                  (write __summa_bench_res)
                  (newline))
                (let ((__summa_bench_s (__summa_bench_measure __summa_bench_k)))
                  (__summa_bench_rep
                    (- __summa_bench_n 1)
                    (if (< (car __summa_bench_s) __summa_bench_best)
                        (car __summa_bench_s)
                        __summa_bench_best)
                    (cdr __summa_bench_s))))))
        (__summa_bench_cal (* __summa_bench_k 2)))))
"""


def run_chez_case(
    chez_bin: str,
    opt_level: int,
    script_text: str,
) -> dict:
    with tempfile.NamedTemporaryFile(
        mode="w", suffix=".ss", encoding="utf-8", delete=False
    ) as tmp:
        tmp.write(script_text)
        tmp_path = tmp.name

    try:
        proc = subprocess.run(
            [chez_bin, "--optimize-level", str(opt_level), "--script", tmp_path],
            capture_output=True,
            text=True,
            check=True,
        )
    finally:
        os.unlink(tmp_path)

    marker = "SUMMA_CHEZ_BENCH "
    for line in proc.stdout.splitlines():
        if line.startswith(marker):
            payload = line[len(marker) :]
            parts = payload.split(" ", 3)
            if len(parts) != 4:
                raise RuntimeError(f"unexpected Chez output line: {line!r}")
            return {
                "calibration_k": int(parts[0]),
                "sample_total_ms": float(parts[1]),
                "eval_ms": float(parts[2]),
                "result": parts[3].strip(),
            }
    raise RuntimeError(
        f"missing {marker!r} line in Chez -O{opt_level} output:\n{proc.stdout}\n{proc.stderr}"
    )


def measure_cold_process(cmd: list[str], expected_out: str, runs: int) -> dict:
    # Warm OS dynamic linker / page cache once before collecting samples.
    warm = subprocess.run(cmd, capture_output=True, text=True, check=True)
    if warm.stdout.strip() != expected_out:
        raise SystemExit(
            f"error: cold startup check {cmd!r} returned {warm.stdout.strip()!r}, expected {expected_out!r}"
        )

    samples_ms: list[float] = []
    for _ in range(runs):
        t0 = time.perf_counter()
        proc = subprocess.run(cmd, capture_output=True, text=True, check=True)
        t1 = time.perf_counter()
        actual = proc.stdout.strip()
        if actual != expected_out:
            raise SystemExit(
                f"error: cold startup check {cmd!r} returned {actual!r}, expected {expected_out!r}"
            )
        samples_ms.append((t1 - t0) * 1000.0)

    return {
        "runs": runs,
        "min_ms": min(samples_ms),
        "median_ms": statistics.median(samples_ms),
        "mean_ms": statistics.fmean(samples_ms),
    }


def geomean(values: list[float]) -> float:
    if not values:
        return 0.0
    return math.exp(sum(math.log(v) for v in values) / len(values))


def format_markdown_table(
    headers: list[str], rows: list[list[str]], align_right: list[bool]
) -> str:
    widths = [len(h) for h in headers]
    for row in rows:
        for idx, cell in enumerate(row):
            widths[idx] = max(widths[idx], len(cell))

    def fmt_row(cells: list[str]) -> str:
        padded = []
        for idx, cell in enumerate(cells):
            if align_right[idx]:
                padded.append(cell.rjust(widths[idx]))
            else:
                padded.append(cell.ljust(widths[idx]))
        return "| " + " | ".join(padded) + " |"

    sep_cells = []
    for idx, width in enumerate(widths):
        dashes = "-" * max(3, width - 1)
        if align_right[idx]:
            sep_cells.append(dashes + ":")
        else:
            sep_cells.append(":" + dashes)
    sep_row = "| " + " | ".join(sep_cells) + " |"

    lines = [fmt_row(headers), sep_row]
    lines.extend(fmt_row(row) for row in rows)
    return "\n".join(lines)


def build_suite_table(cases: list[dict]) -> str:
    headers = [
        "Case",
        "Calls",
        "Summa Eval (ms)",
        "Chez -O2 (ms)",
        "Chez -O3 (ms)",
        "Ratio -O2",
        "Ratio -O3",
        "Allocs/call",
        "Bytes/call",
        "Result",
    ]
    align_right = [False, True, True, True, True, True, True, True, True, True]
    rows: list[list[str]] = []
    for c in cases:
        rows.append(
            [
                c["name"],
                str(c["calls"]),
                f"{c['summa_eval_ms']:.4f}",
                f"{c['chez_o2_ms']:.4f}",
                f"{c['chez_o3_ms']:.4f}",
                f"{c['ratio_o2']:.1f}x",
                f"{c['ratio_o3']:.1f}x",
                f"{c['allocs_per_call']:.2f}",
                f"{c['bytes_per_call']:.1f}",
                c["result"],
            ]
        )
    return format_markdown_table(headers, rows, align_right)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Run side-by-side verified benchmarks comparing summa/scheme against Chez Scheme."
    )
    parser.add_argument(
        "--summa-bin",
        help="Path to summa //benchmarks:scheme binary (default: ./bazel-bin/benchmarks/scheme)",
    )
    parser.add_argument(
        "--no-build",
        action="store_true",
        help="Do not automatically run bazel build if default binary is missing",
    )
    parser.add_argument(
        "--chez-bin",
        help="Path to Chez Scheme binary (auto-discovers /opt/homebrew/bin/chez, chez, scheme, chezscheme)",
    )
    parser.add_argument(
        "--suite",
        choices=("micro", "macro", "all"),
        default="all",
        help="Benchmark suite to run (default: all)",
    )
    parser.add_argument(
        "--scale",
        type=int,
        default=1,
        help="Iteration multiplier passed to summa/scheme (default: 1)",
    )
    parser.add_argument(
        "--repeat",
        type=int,
        default=5,
        help="Measured repetitions per case in both engines (default: 5)",
    )
    parser.add_argument(
        "--min-sample-ms",
        type=float,
        default=20.0,
        help="Minimum calibrated sample duration in ms for Chez Scheme (default: 20.0)",
    )
    parser.add_argument(
        "--cold-runs",
        type=int,
        default=15,
        help="Number of process invocations for cold-startup benchmark (default: 15)",
    )
    parser.add_argument(
        "--jit",
        action="store_true",
        help="Enable Tier 5 baseline native JIT in summa/scheme (--jit)",
    )
    parser.add_argument(
        "--json-out",
        help="Optional path to write full JSON comparison report",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    summa_bin = find_summa_bin(args.summa_bin, args.no_build)
    chez_bin, chez_version = find_chez_bin(args.chez_bin)

    summa_data = run_summa_json(
        summa_bin, args.suite, args.scale, args.repeat, jit=args.jit
    )

    compared_cases: list[dict] = []
    for case in summa_data["cases"]:
        name = case["name"]
        src = dump_summa_case(summa_bin, name, args.scale)
        forms = split_top_level_sexprs(src)
        if not forms:
            raise SystemExit(f"error: --dump-case {name} returned no S-expressions")
        setup_forms = forms[:-1]
        final_form = forms[-1]
        script = build_chez_script(
            setup_forms, final_form, args.repeat, args.min_sample_ms
        )

        chez_o2 = run_chez_case(chez_bin, 2, script)
        chez_o3 = run_chez_case(chez_bin, 3, script)

        expected = case["result"]
        if chez_o2["result"] != expected or chez_o3["result"] != expected:
            raise SystemExit(
                f"RESULT MISMATCH on {name}: "
                f"summa={expected!r}, chez(-O2)={chez_o2['result']!r}, chez(-O3)={chez_o3['result']!r}"
            )

        summa_eval_ms = case["eval_ms"]
        ratio_o2 = summa_eval_ms / chez_o2["eval_ms"]
        ratio_o3 = summa_eval_ms / chez_o3["eval_ms"]

        compared_cases.append(
            {
                "name": name,
                "suite": case["suite"],
                "calls": case["calls"],
                "summa_total_ms": case["total_ms"],
                "summa_eval_ms": summa_eval_ms,
                "summa_ns_per_call": case["ns_per_call"],
                "allocs_per_call": case["allocs_per_call"],
                "bytes_per_call": case["bytes_per_call"],
                "chez_o2_ms": chez_o2["eval_ms"],
                "chez_o2_calibration_k": chez_o2["calibration_k"],
                "chez_o3_ms": chez_o3["eval_ms"],
                "chez_o3_calibration_k": chez_o3["calibration_k"],
                "ratio_o2": ratio_o2,
                "ratio_o3": ratio_o3,
                "result": expected,
                "net_allocs": case["net_allocs"],
            }
        )

    # Cold startup comparison: summa CLI (--eval) vs Chez (--script).
    with tempfile.NamedTemporaryFile(
        mode="w", suffix=".ss", encoding="utf-8", delete=False
    ) as cold_tmp:
        cold_tmp.write("(write (+ 1 2))\n(newline)\n")
        cold_script = cold_tmp.name

    try:
        summa_cold_cmd = [str(summa_bin), "--eval", "(+ 1 2)"]
        if args.jit:
            summa_cold_cmd.insert(1, "--jit")
        cold_summa_cli = measure_cold_process(
            summa_cold_cmd, "3", args.cold_runs
        )
        cold_chez_o2 = measure_cold_process(
            [chez_bin, "--optimize-level", "2", "--script", cold_script],
            "3",
            args.cold_runs,
        )
        cold_chez_o3 = measure_cold_process(
            [chez_bin, "--optimize-level", "3", "--script", cold_script],
            "3",
            args.cold_runs,
        )
    finally:
        os.unlink(cold_script)

    cold_summary = {
        "embed_cold_ms": summa_data["embed_cold_ms"],
        "summa_cli": cold_summa_cli,
        "chez_o2_cli": cold_chez_o2,
        "chez_o3_cli": cold_chez_o3,
    }

    micro_cases = [c for c in compared_cases if c["suite"] == "micro"]
    macro_cases = [c for c in compared_cases if c["suite"] == "macro"]

    def suite_stats(items: list[dict]) -> dict:
        return {
            "count": len(items),
            "geomean_ratio_o2": geomean([c["ratio_o2"] for c in items]),
            "geomean_ratio_o3": geomean([c["ratio_o3"] for c in items]),
        }

    summary = {
        "micro": suite_stats(micro_cases),
        "macro": suite_stats(macro_cases),
        "all": suite_stats(compared_cases),
    }

    report = {
        "summa_bin": str(summa_bin),
        "summa_ndebug": summa_data["ndebug"],
        "chez_bin": chez_bin,
        "chez_version": chez_version,
        "suite": args.suite,
        "scale": args.scale,
        "repeat": args.repeat,
        "min_sample_ms": args.min_sample_ms,
        "cold_startup": cold_summary,
        "summary": summary,
        "cases": compared_cases,
    }

    if args.json_out:
        out_path = Path(args.json_out)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    print(
        f"# Summa Scheme vs Chez Scheme {chez_version} "
        f"(scale={args.scale}, repeat={args.repeat}, min_sample={args.min_sample_ms:.0f}ms)\n"
    )

    print("## Cold Startup (`(+ 1 2)` -> `3`)\n")
    cold_rows = [
        [
            "summa/scheme (in-process embed)",
            f"{summa_data['embed_cold_ms']:.4f}",
            "-",
            "-",
            f"best of {args.repeat}",
        ],
        [
            "summa/scheme (CLI `--eval`)",
            f"{cold_summa_cli['min_ms']:.3f}",
            f"{cold_summa_cli['median_ms']:.3f}",
            f"{cold_summa_cli['mean_ms']:.3f}",
            f"{args.cold_runs} runs",
        ],
        [
            f"Chez Scheme {chez_version} (`-O2 --script`)",
            f"{cold_chez_o2['min_ms']:.3f}",
            f"{cold_chez_o2['median_ms']:.3f}",
            f"{cold_chez_o2['mean_ms']:.3f}",
            f"{args.cold_runs} runs",
        ],
        [
            f"Chez Scheme {chez_version} (`-O3 --script`)",
            f"{cold_chez_o3['min_ms']:.3f}",
            f"{cold_chez_o3['median_ms']:.3f}",
            f"{cold_chez_o3['mean_ms']:.3f}",
            f"{args.cold_runs} runs",
        ],
    ]
    print(
        format_markdown_table(
            ["Target", "Min (ms)", "Median (ms)", "Mean (ms)", "Notes"],
            cold_rows,
            [False, True, True, True, False],
        )
    )
    print()

    if micro_cases:
        print("## Micro-Benchmark Suite (13 cases)\n")
        print(build_suite_table(micro_cases))
        print()

    if macro_cases:
        print("## Macro-Benchmark Suite (10 cases)\n")
        print(build_suite_table(macro_cases))
        print()

    print("## Geometric Mean Slowdown (summa eval_ms / Chez)\n")
    geo_rows = []
    if micro_cases:
        geo_rows.append(
            [
                "micro",
                str(summary["micro"]["count"]),
                f"{summary['micro']['geomean_ratio_o2']:.1f}x",
                f"{summary['micro']['geomean_ratio_o3']:.1f}x",
            ]
        )
    if macro_cases:
        geo_rows.append(
            [
                "macro",
                str(summary["macro"]["count"]),
                f"{summary['macro']['geomean_ratio_o2']:.1f}x",
                f"{summary['macro']['geomean_ratio_o3']:.1f}x",
            ]
        )
    geo_rows.append(
        [
            "all",
            str(summary["all"]["count"]),
            f"{summary['all']['geomean_ratio_o2']:.1f}x",
            f"{summary['all']['geomean_ratio_o3']:.1f}x",
        ]
    )
    print(
        format_markdown_table(
            ["Suite", "Cases", "Geomean vs -O2", "Geomean vs -O3"],
            geo_rows,
            [False, True, True, True],
        )
    )
    print(f"\nVerified exact return value equality across all {len(compared_cases)} cases.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

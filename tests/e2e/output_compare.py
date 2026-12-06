"""Compare an engine's output with its expected-results file without copying the output.

Some expected outputs are several gigabytes (smart_homes q2_none is 2.7 GB), and get_output() already peaks at
about three times its size. Building `header + output` and reading the whole file would add two more copies, so
this reads the file in chunks and compares them with slices of the output.
"""

from pathlib import Path

CHUNK_CHARS = 64 * 1024 * 1024


def output_matches(expected_file: Path, header: str, output: str) -> bool:
    """Whether `expected_file` holds exactly `header` followed by `output`."""
    with expected_file.open(encoding="utf-8") as f:
        if f.read(len(header)) != header:
            return False
        position = 0
        while chunk := f.read(CHUNK_CHARS):
            if output[position : position + len(chunk)] != chunk:
                return False
            position += len(chunk)
    return position == len(output)

#!/usr/bin/env python3
"""Check tracked, staged and untracked files for committed credentials."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAX_TEXT_BYTES = 2_000_000

TEXT_SUFFIXES = {
    "",
    ".c", ".cc", ".cpp", ".cxx",
    ".h", ".hh", ".hpp", ".hxx",
    ".ini", ".json", ".md",
    ".py", ".sh", ".ps1", ".txt",
    ".yaml", ".yml", ".js", ".ts", ".html", ".css", ".csv",
    ".env",
}

DEFINE_RE = re.compile(
    r'^\s*#\s*define\s+(WIFI_SSID|WIFI_PASSWORD)\s+"([^"]*)"',
    re.MULTILINE,
)
BUILD_FLAG_RE = re.compile(
    r"(?:^|\s)-D\s*(WIFI_SSID|WIFI_PASSWORD)\s*=\s*(\S+)",
    re.MULTILINE,
)
INI_RE = re.compile(
    r"^\s*(WIFI_SSID|WIFI_PASSWORD)\s*=\s*(.+?)\s*$",
    re.MULTILINE,
)
JSON_RE = re.compile(r'"wifiPassword"\s*:\s*"([^"]*)"')

PLACEHOLDER_TOKENS = (
    "your-",
    "your_",
    "example",
    "changeme",
    "change-me",
    "placeholder",
    "redacted",
    "<",
    ">",
    "${",
    "********",
)


@dataclass(frozen=True)
class Finding:
    source: str
    path: str
    line: int
    kind: str


def git(*args: str) -> bytes:
    result = subprocess.run(
        ["git", "-C", str(ROOT), *args],
        check=False,
        capture_output=True,
    )
    if result.returncode != 0:
        message = result.stderr.decode("utf-8", "replace").strip()
        raise RuntimeError(message or f"git {' '.join(args)} failed")
    return result.stdout


def split_z(data: bytes) -> list[str]:
    return [item.decode("utf-8", "replace") for item in data.split(b"\0") if item]


def worktree_bytes(path: str) -> bytes | None:
    try:
        return (ROOT / path).read_bytes()
    except OSError:
        return None


def index_bytes(path: str) -> bytes | None:
    result = subprocess.run(
        ["git", "-C", str(ROOT), "show", f":{path}"],
        check=False,
        capture_output=True,
    )
    return result.stdout if result.returncode == 0 else None


def is_example(path: str) -> bool:
    name = Path(path).name.lower()
    return (
        name.startswith(".env.")
        and name.endswith((".example", ".sample", ".template"))
    ) or ".example." in name or ".sample." in name or ".template." in name


def is_secret_name(path: str) -> bool:
    if is_example(path):
        return False
    if path == "data/config.json":
        return True
    name = Path(path).name.lower()
    if name == ".env" or name.startswith(".env."):
        return True
    return bool(re.fullmatch(r"secrets?(\.[a-z0-9_-]+)?\.(h|hpp|ini|env)", name))


def is_text(path: str, content: bytes) -> bool:
    if len(content) > MAX_TEXT_BYTES:
        return False
    if Path(path).suffix.lower() not in TEXT_SUFFIXES:
        return False
    return b"\0" not in content[:8192]


def is_placeholder(value: str) -> bool:
    cleaned = value.strip().strip('"').strip("'").strip("\\")
    if not cleaned:
        return True
    lower = cleaned.lower()
    return any(token in lower for token in PLACEHOLDER_TOKENS)


def line_number(text: str, offset: int) -> int:
    return text.count("\n", 0, offset) + 1


def iter_findings(path: str, content: bytes):
    if not is_text(path, content):
        return
    text = content.decode("utf-8", "replace")
    for match in DEFINE_RE.finditer(text):
        if not is_placeholder(match.group(2)):
            yield line_number(text, match.start()), f"defines non-empty {match.group(1)}"
    for match in BUILD_FLAG_RE.finditer(text):
        if not is_placeholder(match.group(2)):
            yield line_number(text, match.start()), f"sets {match.group(1)} via a build flag"
    for match in INI_RE.finditer(text):
        if not is_placeholder(match.group(2)):
            yield line_number(text, match.start()), f"sets {match.group(1)} in an INI entry"
    for match in JSON_RE.finditer(text):
        if not is_placeholder(match.group(1)):
            yield line_number(text, match.start()), "contains a non-empty wifiPassword"


def scan(source: str, path: str, content: bytes | None, findings: list[Finding]) -> None:
    if content is None:
        return
    if is_secret_name(path):
        findings.append(Finding(source, path, 0, "is a credential file"))
        return
    for line, kind in iter_findings(path, content):
        findings.append(Finding(source, path, line, kind))


def collect(staged_only: bool) -> list[Finding]:
    findings: list[Finding] = []
    seen: set[tuple[str, str]] = set()

    if staged_only:
        paths = split_z(
            git("diff", "--cached", "--name-only", "--diff-filter=ACMR", "-z")
        )
        for path in paths:
            key = ("index", path)
            if key not in seen:
                seen.add(key)
                scan("index", path, index_bytes(path), findings)
        return findings

    for path in split_z(git("ls-files", "-z")):
        key = ("worktree", path)
        if key not in seen:
            seen.add(key)
            scan("worktree", path, worktree_bytes(path), findings)

    staged = split_z(
        git("diff", "--cached", "--name-only", "--diff-filter=ACMR", "-z")
    )
    for path in staged:
        key = ("index", path)
        if key not in seen:
            seen.add(key)
            scan("index", path, index_bytes(path), findings)

    for path in split_z(git("ls-files", "--others", "--exclude-standard", "-z")):
        key = ("worktree", path)
        if key not in seen:
            seen.add(key)
            scan("worktree", path, worktree_bytes(path), findings)

    return findings


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--staged",
        action="store_true",
        help="scan only the git index instead of the working tree",
    )
    args = parser.parse_args()

    try:
        findings = collect(args.staged)
    except RuntimeError as error:
        print(f"FAIL: {error}")
        return 1

    if findings:
        for finding in findings:
            label = "staged " if finding.source == "index" else ""
            location = (
                finding.path
                if finding.line == 0
                else f"{finding.path}:{finding.line}"
            )
            print(f"FAIL: {label}{location} {finding.kind}")
        print(f"FAIL: {len(findings)} potential credential finding(s)")
        print(
            "Move local values to src/app/secrets.h (git-ignored) and rotate "
            "anything that was already pushed."
        )
        return 1

    print("OK: no credentials or secret files found")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

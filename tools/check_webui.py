#!/usr/bin/env python3
"""Check the built dashboard for missing DOM ids, missing assets and size."""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WEB = ROOT / "web"
DATA = ROOT / "data"
PARTITION_BYTES = 0x1F0000


def fail(message: str) -> None:
    print(f"FAIL: {message}")
    sys.exit(1)


def main() -> int:
    html = (WEB / "index.html").read_text(encoding="utf-8")
    html_ids = set(re.findall(r'id="([^"]+)"', html))

    ts_text = "\n".join(
        path.read_text(encoding="utf-8")
        for path in sorted((WEB / "src").rglob("*.ts"))
    )
    used_ids = set(re.findall(r"need(?:<[^>]+>)?\('([^']+)'\)", ts_text))
    used_ids.update(re.findall(r"getElementById\('([^']+)'\)", ts_text))
    used_ids.update(re.findall(r"\bsetText\('([^']+)'", ts_text))
    used_ids.update(
        quoted
        for call in re.findall(r"setDisabled\(.*?\)", ts_text, re.DOTALL)
        for quoted in re.findall(r"'([^']+)'", call)
    )
    used_ids.update(re.findall(r"querySelector(?:All)?\('#([A-Za-z0-9_-]+)", ts_text))

    missing = sorted(used_ids - html_ids)
    if missing:
        fail(f"TS references ids missing from web/index.html: {', '.join(missing)}")

    built_index = DATA / "index.html"
    if not built_index.exists():
        fail("data/index.html is missing; run `npm run build` in web/")

    built = built_index.read_text(encoding="utf-8")
    for asset in re.findall(r'(?:src|href)="(/[^"]+)"', built):
        target = DATA / asset.lstrip("/")
        if not target.exists():
            fail(f"built asset missing: {target.relative_to(ROOT)}")

    total = sum(path.stat().st_size for path in DATA.rglob("*") if path.is_file())
    if total > PARTITION_BYTES:
        fail(f"dashboard payload {total} bytes exceeds partition {PARTITION_BYTES} bytes")

    print(f"dashboard ids checked: {len(used_ids)} used, {len(html_ids)} defined")
    print(f"dashboard payload: {total} bytes / {PARTITION_BYTES} bytes")
    print("OK: dashboard references and payload are valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

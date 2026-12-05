#!/usr/bin/env python3
"""Strictly verify one actor's full cross-client lifecycle from bounded logs."""

from __future__ import annotations

import argparse
import re
from pathlib import Path
from typing import Iterable


MAX_LOG_BYTES = 32 * 1024 * 1024
MAX_LOG_LINES = 250_000
MAX_PROOF_RECORDS = 100_000
RECORD_RE = re.compile(
    r"^\[coop-lifecycle-proof\] event="
    r"(authoritative_birth|remote_create_queued|remote_created|remote_draw|"
    r"authoritative_delete|remote_delete_applied|tombstone_acknowledged) "
    r"id=([0-9A-Fa-f]{16}) profile=0x([0-9A-Fa-f]{4})"
    r"(?: snapshot=[0-9]+ tombstone=[0-9]+"
    r" revision=[0-9A-Fa-f]{8} player=[1-4])?\s*$"
)
REQUIRED = (
    "authoritative_birth",
    "remote_create_queued",
    "remote_created",
    "remote_draw",
    "authoritative_delete",
    "remote_delete_applied",
    "tombstone_acknowledged",
)
ROLE_EVENTS = {
    "simulator": {"authoritative_birth", "authoritative_delete"},
    "client": {
        "remote_create_queued", "remote_created", "remote_draw",
        "remote_delete_applied",
    },
    "server": {"tombstone_acknowledged"},
}


def _read_bounded(path: Path) -> str:
    size = path.stat().st_size
    if size > MAX_LOG_BYTES:
        raise ValueError(f"log exceeds {MAX_LOG_BYTES} byte limit: {path}")
    data = path.read_bytes()
    if len(data) > MAX_LOG_BYTES:
        raise ValueError(f"log grew past {MAX_LOG_BYTES} byte limit: {path}")
    text = data.decode("utf-8", errors="replace")
    if text.count("\n") > MAX_LOG_LINES:
        raise ValueError(f"log exceeds {MAX_LOG_LINES} line limit: {path}")
    return text


def _records(text: str, permitted: set[str]) -> dict[tuple[str, str], set[str]]:
    result: dict[tuple[str, str], set[str]] = {}
    count = 0
    for line in text.splitlines():
        if not line.startswith("[coop-lifecycle-proof]"):
            continue
        count += 1
        if count > MAX_PROOF_RECORDS:
            raise ValueError(f"proof record count exceeds {MAX_PROOF_RECORDS}")
        match = RECORD_RE.fullmatch(line)
        if match is None:
            continue
        event, actor_id, profile = match.groups()
        if event not in permitted:
            continue
        identity = (actor_id.upper(), profile.upper())
        result.setdefault(identity, set()).add(event)
    return result


def inspect_logs(simulator_text: str, client_text: str,
                 server_text: str) -> tuple[bool, str]:
    """Return PASS only for one actor with all seven explicit proof records."""
    grouped: dict[str, dict[tuple[str, str], set[str]]] = {
        "simulator": _records(simulator_text, ROLE_EVENTS["simulator"]),
        "client": _records(client_text, ROLE_EVENTS["client"]),
        "server": _records(server_text, ROLE_EVENTS["server"]),
    }
    identities = set().union(*(set(events) for events in grouped.values()))
    complete: list[tuple[str, str]] = []
    for identity in identities:
        observed: set[str] = set()
        for events in grouped.values():
            observed.update(events.get(identity, set()))
        if all(event in observed for event in REQUIRED):
            complete.append(identity)
    if complete:
        actor_id, profile = sorted(complete)[0]
        return True, (
            f"PASS actor={actor_id} profile=0x{profile}: birth, replica queue, "
            "registration, draw, authoritative deletion, remote deletion, and "
            "server acknowledgment all have explicit matching proof records."
        )

    all_events: set[str] = set()
    for per_role in grouped.values():
        for events in per_role.values():
            all_events.update(events)
    missing = [event for event in REQUIRED if event not in all_events]
    detail = ", ".join(missing) if missing else "matching actor/profile identity"
    return False, f"INCOMPLETE: missing explicit lifecycle evidence for {detail}."


def inspect_paths(simulator_log: Path, client_log: Path,
                  server_log: Path) -> tuple[bool, str]:
    paths = (simulator_log, client_log, server_log)
    missing = [str(path) for path in paths if not path.is_file()]
    if missing:
        return False, "INCOMPLETE: missing log(s): " + ", ".join(missing)
    try:
        return inspect_logs(*(_read_bounded(path) for path in paths))
    except (OSError, ValueError) as error:
        return False, f"INCOMPLETE: cannot safely inspect logs: {error}"


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--simulator-log", required=True, type=Path)
    parser.add_argument("--client-log", required=True, type=Path)
    parser.add_argument("--server-log", required=True, type=Path)
    args = parser.parse_args(argv)
    passed, message = inspect_paths(
        args.simulator_log, args.client_log, args.server_log
    )
    print(message)
    return 0 if passed else 2


if __name__ == "__main__":
    raise SystemExit(main())

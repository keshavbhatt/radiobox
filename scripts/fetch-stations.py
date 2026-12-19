#!/usr/bin/env python3
"""Fetch radio-browser.info's station list and write the seed Radiobird ships with.

The app reads the seed at its first start, so stations are there at once and without the
internet; the daily refresh keeps the list current afterwards. The seed is not kept in git (it
is several MB and changes every day): run this before a release build, or once for a dev build.

    scripts/fetch-stations.py                      # writes data/stations.seed
    scripts/fetch-stations.py --out /tmp/x.seed
    scripts/fetch-stations.py --from-json all.json # from a list fetched before, no network

The request carries only a generic User-Agent. Python standard library only.

Seed format (read by src/services/catalogue/seed_file.cpp): UTF-8 lines, tab-separated, the
most played station first, compressed as Qt's qCompress() does (a 4-byte big-endian length of
the plain bytes, then a zlib stream):

    #radiobird-seed<TAB>1<TAB><fetched at, epoch seconds><TAB><number of stations>
    <column names>
    <one station per line>
"""

import argparse
import datetime
import json
import random
import socket
import struct
import sys
import time
import urllib.request
import zlib
from pathlib import Path

USER_AGENT = "Radiobird/0.1 (station list fetch)"
DISCOVERY_HOST = "all.api.radio-browser.info"
FORMAT_VERSION = 1
COLUMNS = [
    "stationuuid", "name", "url", "url_resolved", "homepage", "favicon", "tags", "country",
    "countrycode", "state", "language", "languagecodes", "codec", "bitrate", "hls", "votes",
    "clickcount", "clicktrend", "lastchange", "geo_lat", "geo_long",
]
TIMEOUT = 120


def servers():
    """The API servers by DNS, in random order, as radio-browser asks clients to do."""
    names = set()
    try:
        for info in socket.getaddrinfo(DISCOVERY_HOST, 443, proto=socket.IPPROTO_TCP):
            address = info[4][0]
            try:
                names.add(socket.gethostbyaddr(address)[0])
            except OSError:
                continue
    except OSError as error:
        print(f"DNS lookup of {DISCOVERY_HOST} failed: {error}", file=sys.stderr)
    found = sorted(names)
    random.shuffle(found)
    return found or [DISCOVERY_HOST]


def download():
    for server in servers():
        url = f"https://{server}/json/stations?hidebroken=true&limit=1000000"
        request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
        print(f"fetching from {server} ...", file=sys.stderr)
        try:
            with urllib.request.urlopen(request, timeout=TIMEOUT) as response:
                return response.read()
        except OSError as error:
            print(f"  {server} failed: {error}", file=sys.stderr)
    sys.exit("no radio-browser server answered")


def clean(value):
    if value is None:
        return ""
    if isinstance(value, bool):
        return "1" if value else "0"
    return " ".join(str(value).split())


def epoch(station):
    text = station.get("lastchangetime_iso8601") or ""
    try:
        when = datetime.datetime.fromisoformat(text.replace("Z", "+00:00"))
        return str(int(when.timestamp()))
    except ValueError:
        return "0"


def seed_bytes(stations, fetched_at):
    usable = [s for s in stations if s.get("stationuuid") and (s.get("url") or "").strip()]
    usable.sort(key=lambda s: (-(s.get("clickcount") or 0), -(s.get("votes") or 0), s["stationuuid"]))
    lines = [f"#radiobird-seed\t{FORMAT_VERSION}\t{fetched_at}\t{len(usable)}", "\t".join(COLUMNS)]
    for s in usable:
        row = dict(s, lastchange=epoch(s))
        lines.append("\t".join(clean(row.get(c)) for c in COLUMNS))
    plain = ("\n".join(lines) + "\n").encode("utf-8")
    return struct.pack(">I", len(plain)) + zlib.compress(plain, 9), len(usable), len(plain)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    root = Path(__file__).resolve().parent.parent
    parser.add_argument("--out", type=Path, default=root / "data" / "stations.seed")
    parser.add_argument("--from-json", type=Path, help="a list fetched before (/json/stations)")
    parser.add_argument("--keep-json", type=Path, help="also save the fetched list here")
    args = parser.parse_args()

    started = time.monotonic()
    if args.from_json:
        raw = args.from_json.read_bytes()
        fetched_at = int(args.from_json.stat().st_mtime)
    else:
        raw = download()
        fetched_at = int(time.time())
        if args.keep_json:
            args.keep_json.write_bytes(raw)
    stations = json.loads(raw)
    data, count, plain = seed_bytes(stations, fetched_at)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    temporary = args.out.with_suffix(".part")
    temporary.write_bytes(data)
    temporary.replace(args.out)
    print(f"{count} stations: {len(raw):,} bytes of JSON, {plain:,} bytes plain, "
          f"{len(data):,} bytes written to {args.out} in {time.monotonic() - started:.1f} s")


if __name__ == "__main__":
    main()

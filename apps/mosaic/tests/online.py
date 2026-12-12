"""Check actual site parser results through a running Mosaic and browser extension."""
import argparse
import json
import sys
from urllib.error import HTTPError, URLError
from urllib.parse import quote
from urllib.request import urlopen

SITES = ("avbase", "avdanyuwiki", "javdb", "javlib", "javtxt")
WORK_FIELDS = (
    "jp_title", "title", "cn_title", "director", "release_date", "maker", "runtime",
    "length", "series", "label", "genre", "tag_list", "actress", "actress_list",
    "actor_list", "cover", "image", "cover_url_list", "fanart", "fanart_url_list",
    "fanza_video_ids", "fanza_dvd_ids"
)


def usable(value):
    if isinstance(value, str):
        return bool(value.strip(" \t\r\n-—–－"))
    if isinstance(value, list):
        return any(usable(item) for item in value)
    return isinstance(value, (int, float)) and not isinstance(value, bool) and value > 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bridge", default="http://127.0.0.1:56790")
    parser.add_argument("--serial", required=True, help="Known work available on selected sources")
    parser.add_argument("--site", action="append", choices=SITES, help="Repeat to select sources")
    args = parser.parse_args()
    endpoint = args.bridge.rstrip("/") + "/api/v1/work/" + quote(args.serial, safe="")
    try:
        with urlopen(endpoint, timeout=225) as response:
            result = json.load(response)
    except HTTPError as error:
        status = " (check the browser extension connection)" if error.code == 503 else ""
        print(f"Mosaic returned HTTP {error.code}{status}", file=sys.stderr)
        return 1
    except (URLError, OSError, ValueError) as error:
        print(f"Mosaic request failed: {error}", file=sys.stderr)
        return 1

    per_site = result.get("per_site") or {}
    failed = not result.get("ok") or not result.get("data")
    if failed:
        print("Mosaic returned no merged work", file=sys.stderr)
    for site in dict.fromkeys(args.site or SITES):
        entry = per_site.get(site) or {}
        status = entry.get("status")
        fields = entry.get("data") if status else entry
        available = isinstance(fields, dict) and any(usable(fields.get(key)) for key in WORK_FIELDS)
        print(f"{site}: {'parsed' if available else status or 'no usable parser result'}")
        failed |= not available
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())

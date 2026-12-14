#!/usr/bin/env python3
"""Build the optional initial people archive and publish it to Darkeye's R2 bucket."""

import argparse
import hashlib
import json
import os
from pathlib import Path
from zipfile import ZIP_STORED, ZipFile, ZipInfo

from export_init_people import DEFAULT_OUTPUT, IMAGE_NAME, SQL_NAME, verify_sql
from package import file_sha256


PUBLIC_SCHEMA = "3"
PREFIX = f"data/people-seed/v{PUBLIC_SCHEMA}"
MAX_ARCHIVE_SIZE = 32 * 1024 * 1024


def build(source: Path, output: Path) -> tuple[Path, Path]:
    sql = (source / SQL_NAME).read_bytes()
    if not 0 < len(sql) <= 1024 * 1024:
        raise ValueError(f"Invalid seed SQL size: {len(sql)}")
    images = verify_sql(sql.decode("utf-8"))

    output.mkdir(parents=True, exist_ok=True)
    # JPEGs are already compressed. Store entries with stable metadata so that
    # building twice from identical input gives the same URL and checksum.
    archive = output / "people-seed.zip"
    with ZipFile(archive, "w", allowZip64=False) as bundle:
        bundle.writestr(ZipInfo(SQL_NAME), sql, compress_type=ZIP_STORED)
        for folder, filename in sorted(images):
            if not IMAGE_NAME.fullmatch(filename):
                raise ValueError(f"Invalid seed avatar filename: {filename}")
            data = (source / folder / filename).read_bytes()
            if hashlib.sha256(data).hexdigest() != filename.split(".")[0][5:]:
                raise ValueError(f"Avatar content does not match its filename: {folder}/{filename}")
            bundle.writestr(ZipInfo(f"{folder}/{filename}"), data, compress_type=ZIP_STORED)

    entries = 1 + len(images)
    size = archive.stat().st_size
    if entries > 2048 or size > MAX_ARCHIVE_SIZE:
        raise ValueError(f"Seed archive exceeds the client limits: {size} bytes, {entries} files")
    digest = file_sha256(archive)
    archive = archive.replace(output / f"people-seed-{digest}.zip")
    manifest = output / "latest.json"
    manifest.write_text(json.dumps({
        "schema": PUBLIC_SCHEMA,
        "archive": archive.name,
        "size": size,
        "sha256": digest,
    }, indent=2) + "\n", encoding="utf-8")
    return archive, manifest


def publish(archive: Path, manifest: Path) -> None:
    required = ("R2_ENDPOINT_URL", "R2_BUCKET", "AWS_ACCESS_KEY_ID", "AWS_SECRET_ACCESS_KEY")
    missing = [key for key in required if not os.environ.get(key)]
    if missing:
        raise RuntimeError("Missing R2 configuration: " + ", ".join(missing))

    import boto3
    s3 = boto3.client("s3", endpoint_url=os.environ["R2_ENDPOINT_URL"], region_name="auto")
    bucket = os.environ["R2_BUCKET"]
    s3.upload_file(str(archive), bucket, f"{PREFIX}/{archive.name}",
                   ExtraArgs={"ContentType": "application/zip",
                              "CacheControl": "public, max-age=31536000, immutable"})
    s3.upload_file(str(manifest), bucket, f"{PREFIX}/latest.json",
                   ExtraArgs={"ContentType": "application/json",
                              "CacheControl": "no-cache, max-age=0, must-revalidate"})


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=DEFAULT_OUTPUT,
                        help="Directory produced by export_init_people.py")
    parser.add_argument("--output", type=Path, default=Path("out/people-seed"),
                        help="Local output directory (default: out/people-seed)")
    parser.add_argument("--publish", action="store_true",
                        help="Upload the archive and then the manifest using the release R2 credentials")
    args = parser.parse_args()
    archive, manifest = build(args.source, args.output)
    for asset in (archive, manifest):
        print(f"{asset} -> https://darkeye.win/{PREFIX}/{asset.name}")
    if args.publish:
        publish(archive, manifest)


if __name__ == "__main__":
    main()

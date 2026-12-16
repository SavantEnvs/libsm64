#!/usr/bin/env python3
"""Run upstream's import-mario-geo.py without network access.

The upstream script downloads actors/mario/{geo,model}.inc.c from n64decomp/sm64 at a pinned commit
and rewrites them into src/decomp/mario/. The Dockerfile caches those two files (sha256-verified) under
/opt/toolchains/deps/sm64-mario-<commit>/src; this wrapper serves upstream's URLs from that cache and
then runs the unmodified upstream script, so the generated sources are byte-identical to an online build.
Usage: import_mario_geo_offline.py <cache dir>   (run from the repo root)
"""
import io
import os
import runpy
import sys
import urllib.request

cache = sys.argv[1]


def offline_urlopen(url, *args, **kwargs):
    path = os.path.join(cache, url.split("/sm64/", 1)[1].split("/", 1)[1])
    return io.BytesIO(open(path, "rb").read())


urllib.request.urlopen = offline_urlopen
runpy.run_path("import-mario-geo.py", run_name="__main__")

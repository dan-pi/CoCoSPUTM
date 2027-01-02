#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only

"""Check a running VCC Debug Server and report the DAP features it exposes."""

import argparse
import json

from vccdap import VCCDAP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, required=True,
                        help="VCC Debug Server Listen Port")
    args = parser.parse_args()
    with VCCDAP(args.host, args.port) as dap:
        capabilities = dap.initialize()
        print(f"Connected to VCC DAP at {args.host}:{args.port}")
        print("Capabilities:")
        print(json.dumps(capabilities, indent=2, sort_keys=True))
        print("Threads:")
        print(json.dumps(dap.threads(), indent=2))


if __name__ == "__main__":
    main()

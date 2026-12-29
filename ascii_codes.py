#!/usr/bin/env python3
"""Output decimal ASCII codes for capital letters (and digits), XX for anything else.
   Used"""

import sys


def main() -> None:
    if len(sys.argv) < 2:
        print("Usage: ascii_codes.py <string>")
        return

    input_str = sys.argv[1]
    results = []

    for ch in input_str:
        upper_ch = ch.upper()
        if ("0" <= upper_ch <= "9") or ("A" <= upper_ch <= "Z"):
            results.append(str(ord(upper_ch)))
        else:
            results.append("XX")

    print(" ".join(results))


if __name__ == "__main__":
    main()

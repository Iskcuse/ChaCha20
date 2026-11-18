#!/usr/bin/env python3
"""
Generate fresh random keys for include/secrets.h and for the decrypt monitor.

    python tools/make_keys.py

Copy the printed C arrays into firmware/include/secrets.h and keep the hex
strings for tools/decrypt_monitor.py. Never commit real keys.
"""
import os


def c_array(name: str, key: bytes) -> str:
    rows = [", ".join(f"0x{b:02x}" for b in key[i:i + 8]) for i in range(0, len(key), 8)]
    return (f"static const uint8_t {name}[{len(key)}] = {{\n    "
            + ",\n    ".join(rows) + "};")


def main() -> None:
    chacha = os.urandom(32)
    aes = os.urandom(16)
    print("/* ---- paste into firmware/include/secrets.h ---- */")
    print(c_array("CHACHA_KEY", chacha))
    print(c_array("AES_KEY", aes))
    print("\n# ---- for tools/decrypt_monitor.py ----")
    print(f"--chacha-key {chacha.hex()} --aes-key {aes.hex()}")


if __name__ == "__main__":
    main()

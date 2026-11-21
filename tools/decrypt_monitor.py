#!/usr/bin/env python3
"""
Live view of the benchmark traffic: what the broker (and an eavesdropper)
sees, next to what the receiver gets after decryption.

    python tools/decrypt_monitor.py --chacha-key <64 hex chars> --aes-key <32 hex chars>

The keys are printed by tools/make_keys.py (or take them from include/secrets.h).
It also proves interoperability: messages encrypted by our own C code on the
ESP32 are verified and decrypted here by an independent library
(pyca/cryptography).

Good for the video: run it next to the serial monitor.
"""
import argparse
import sys

try:
    import paho.mqtt.client as mqtt
    from cryptography.exceptions import InvalidTag
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM, ChaCha20Poly1305
except ImportError:
    sys.exit("Missing packages:  pip install -r tools/requirements.txt")

NONCE = 12
TAG = 16

DEMO_CHACHA_KEY = bytes(range(0x80, 0xa0)).hex()
DEMO_AES_KEY = bytes(range(16)).hex()


def decrypt(cipher: str, topic: str, data: bytes, ckey: bytes, akey: bytes):
    """Returns (plaintext or None, status text)."""
    aad = topic.encode()
    nonce, body = data[:NONCE], data[NONCE:]
    try:
        if cipher == "plain":
            return data, "not encrypted"
        if cipher == "chacha20":
            # firmware starts the keystream at block counter 1 (like the AEAD)
            full_nonce = (1).to_bytes(4, "little") + nonce
            dec = Cipher(algorithms.ChaCha20(ckey, full_nonce), mode=None).decryptor()
            return dec.update(body), "decrypted (no integrity check!)"
        if cipher in ("chacha20-poly1305", "mbedtls-chachapoly"):
            return ChaCha20Poly1305(ckey).decrypt(nonce, body, aad), "tag OK"
        if cipher == "aes128-ctr":
            dec = Cipher(algorithms.AES(akey), modes.CTR(nonce + bytes(4))).decryptor()
            return dec.update(body), "decrypted (no integrity check!)"
        if cipher == "aes128-gcm":
            return AESGCM(akey).decrypt(nonce, body, aad), "tag OK"
    except InvalidTag:
        return None, "TAG INVALID - message was modified or wrong key"
    return None, "unknown cipher"


def short_hex(b: bytes, n: int = 24) -> str:
    h = b[:n].hex(" ")
    return h + (" ..." if len(b) > n else "")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="localhost")
    ap.add_argument("--port", type=int, default=1883)
    ap.add_argument("--chacha-key", default=DEMO_CHACHA_KEY, help="64 hex characters")
    ap.add_argument("--aes-key", default=DEMO_AES_KEY, help="32 hex characters")
    ap.add_argument("--every", type=int, default=10, help="show every N-th message")
    args = ap.parse_args()
    ckey, akey = bytes.fromhex(args.chacha_key), bytes.fromhex(args.aes_key)
    counter = {"n": 0}

    try:
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    except AttributeError:
        client = mqtt.Client()

    def on_connect(c, userdata, flags, reason_code, properties=None):
        c.subscribe("bench/+/echo/#")
        c.subscribe("bench/+/data/#")
        print("Listening on bench/+/echo/# and bench/+/data/# ...\n")

    def on_message(c, userdata, msg):
        counter["n"] += 1
        if counter["n"] % args.every:
            return
        cipher = msg.topic.rsplit("/", 1)[-1]
        plain, status = decrypt(cipher, msg.topic, msg.payload, ckey, akey)
        print(f"[{cipher}] {msg.topic}  ({len(msg.payload)} bytes on the wire)")
        print(f"   on the wire : {short_hex(msg.payload)}")
        if plain is not None:
            seq = int.from_bytes(plain[:4], "little") if len(plain) >= 4 else -1
            print(f"   plaintext   : seq={seq}  {short_hex(plain[4:], 16)}")
        print(f"   status      : {status}\n")

    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(args.host, args.port, keepalive=60)
    try:
        client.loop_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()

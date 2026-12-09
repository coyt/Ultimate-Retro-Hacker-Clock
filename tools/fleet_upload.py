"""Roll one ESP32-S3 application image out to this clock, slaves first."""
import argparse
import getpass
import importlib.util
import ipaddress
import json
import os
from pathlib import Path
import re
import sys
import time
import urllib.error
import urllib.request


def read_nodes(path):
    if not path.is_file():
        raise ValueError("Copy fleet.example.json to fleet.json and enter all six panel IPs.")
    nodes = json.loads(path.read_text(encoding="utf-8-sig")).get("nodes")
    if not isinstance(nodes, list) or len(nodes) != 6:
        raise ValueError("fleet.json must list the six panels in HHMMSS order.")
    ips = set()
    for node in nodes:
        if not isinstance(node, dict):
            raise ValueError("Each fleet entry must be an object.")
        ip = ipaddress.IPv4Address(node.get("ip", ""))
        docs_net = ipaddress.IPv4Network("192.0.2.0/24")
        if ip in docs_net or ip.is_unspecified or ip.is_multicast or str(ip) in ips:
            raise ValueError(f"Replace duplicate, placeholder or invalid panel address {ip}.")
        ips.add(str(ip))
        device_id = node.get("deviceId")
        if device_id is not None and not re.fullmatch(r"[0-9A-Fa-f]{12}", device_id):
            raise ValueError(f"{ip} deviceId must contain twelve hexadecimal digits.")
    return nodes


def image_sha(path):
    # First image segment starts with the ESP-IDF esp_app_desc_t descriptor.
    with path.open("rb") as image:
        header = image.read(208)
    if (len(header) != 208 or header[0] != 0xE9
            or int.from_bytes(header[12:14], "little") != 9
            or header[32:36] != bytes.fromhex("3254cdab")):
        raise ValueError("Select an ESP32-S3 firmware.bin application image.")
    return header[176:208].hex()


def read_identity(opener, node):
    req = urllib.request.Request(f"http://{node['ip']}/api/identity",
                                 headers={"Cache-Control": "no-cache"})
    with opener.open(req, timeout=2) as reply:
        raw = reply.read(1025)
    if len(raw) > 1024:
        raise ValueError("Unexpected identity reply size.")
    identity = json.loads(raw)
    for key, length in (("deviceId", 12), ("bootId", 8), ("buildSha", 64)):
        value = identity.get(key)
        if not isinstance(value, str) or not re.fullmatch(rf"[0-9a-fA-F]{{{length}}}", value):
            raise ValueError(f"Invalid VFD identity field {key} from {node['ip']}.")
        identity[key] = value.lower()
    return identity


def load_espota(path):
    spec = importlib.util.spec_from_file_location("vfd_espota", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def wait_for_reboot(opener, node, previous, expected_sha):
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        time.sleep(1)
        try:
            current = read_identity(opener, node)
        except (OSError, ValueError):
            continue
        if current["deviceId"] != previous["deviceId"]:
            raise ValueError(f"{node['ip']} now belongs to a different panel.")
        if current["bootId"] != previous["bootId"] and current["buildSha"] == expected_sha:
            return True
    return False


def upload(config, image, espota_path, check):
    nodes = read_nodes(config)
    expected_sha = image_sha(image)
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    identities = {}
    for node in nodes:
        previous = read_identity(opener, node)
        ip = node["ip"]
        expected_id = node.get("deviceId", previous["deviceId"]).lower()
        if previous["deviceId"] != expected_id:
            raise ValueError(f"{ip} deviceId differs from fleet.json.")
        if previous["deviceId"] in (info["deviceId"] for info in identities.values()):
            raise ValueError(f"Two addresses identify the same panel ({ip}).")
        identities[ip] = previous
        print(f"{node.get('label', ip)}   {ip}   ID {previous['deviceId'].upper()}")
    if check:
        print("Fleet preflight complete.")
        return
    passwords = {}
    for node in nodes:
        env_key = node.get("passwordEnv", "VFD_OTA_PASSWORD")
        if env_key not in passwords:
            password = os.environ.get(env_key) or getpass.getpass(f"OTA password for {env_key}: ")
            if not password:
                raise ValueError(f"Set {env_key} to the OTA password for this panel.")
            passwords[env_key] = password
    espota = load_espota(espota_path)
    for node in nodes[1:] + nodes[:1]:
        ip = node["ip"]
        print(f"Uploading {image.name} to {node.get('label', ip)} ({ip})", flush=True)
        password = passwords[node.get("passwordEnv", "VFD_OTA_PASSWORD")]
        status = espota.main(["--ip", ip, "--port", "3232", "--file", str(image), "--auth", password])
        # A restart can close the upload socket before its final acknowledgement.
        if not wait_for_reboot(opener, node, identities[ip], expected_sha):
            raise RuntimeError(f"{ip} failed reboot/image verification (espota {status}). Fleet update stopped.")
        print(f"Verified {ip} restarted into {expected_sha[:12]}.", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, required=True)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--espota", type=Path, required=True)
    parser.add_argument("--check", action="store_true", help="Validate image and query all six identities only")
    args = parser.parse_args()
    try:
        upload(args.config, args.image, args.espota, args.check)
    except (EOFError, OSError, ValueError, RuntimeError, KeyError, TypeError) as error:
        print(f"Fleet upload: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "esptool>=5,<6",
#     "pyserial>=3.5",
#     "requests>=2.31",
#     "platformio>=6.1,<7",
#     "esp-idf-nvs-partition-gen",
# ]
# ///

"""
Production batch firmware upload script for OTthing devices.

Run with `uv run Firmware/tools/production.py` from the repository root.

Handles:
- Stable USB device detection (VID/PID)
- Bootloader, firmware, and partitions upload
- Device configuration (MAC reading, hard reset, network setup)
- Slave test data upload (HTTP 200 required before TCP stream verification)
- Batch mode with continuous device reprogramming
"""

import os
import sys
import socket
import subprocess
import time
import webbrowser
import shutil
import serial
import tempfile
from types import SimpleNamespace

try:
    import winsound  # Windows-only, optional
except ImportError:
    winsound = None

# ANSI colour output
if sys.platform == "win32":
    os.system("")  # enable VT processing on Windows
_RED    = "\033[91m"
_GREEN  = "\033[92m"
_YELLOW = "\033[93m"
_CYAN   = "\033[96m"
_RESET  = "\033[0m"

def _ok(msg):   print(f"{_GREEN}{msg}{_RESET}")
def _err(msg):  print(f"{_RED}{msg}{_RESET}")
def _warn(msg): print(f"{_YELLOW}{msg}{_RESET}")
def _act(msg):  print(f"{_CYAN}{msg}{_RESET}")

def OTFLOAT(d):
    i = int(d);
    f = (d - i) * 256
    return i<<8 | int(f)

def HB(i):
    return (i << 8)

def HLB(h, l):
    return (h << 8) | l

TESTDATA = {
    "status": "0000",
    "fault_flags": "0000",
    "vent_fault_flags": "0000",
    "oem_diag_code": 0,
    "slave_config_member": HB(0b00100001) | 8,
    "vent_slave_config_member": HB(0b00000110) | 8,
    "slave_ot_version": HLB(4, 2),
    "vent_ot_version": HLB(4,2 ),
    "slave_prod_version": HLB(1, 0),
    "vent_prod_version": HLB(1, 0),
    "rel_mod": 63,
    "ch_pressure": OTFLOAT(1.2),
    "dhw_flow_rate": OTFLOAT(0.7),
    "dhw_t": OTFLOAT(45.0),
    "outside_t": OTFLOAT(20.0),
    "return_t": OTFLOAT(35.0),
    "flow_t2": OTFLOAT(50.0),
    "dhw_t2": OTFLOAT(45.0),
    "exhaust_t": OTFLOAT(60.0),
    "boiler_heat_ex_t": OTFLOAT(55.0),
    "boiler_fan": HLB(30, 31),
    "flame_current": OTFLOAT(17.8),
    "rel_vent": 55,
    "rel_hum_exhaust": 74,
    "co2_exhaust": 1200,
    "supply_inlet_t": OTFLOAT(22.0),
    "supply_outlet_t": OTFLOAT(22.0),
    "exhaust_inlet_t": OTFLOAT(22.0),
    "exhaust_outlet_t": OTFLOAT(22.0),
    "exhaust_fan_speed": 4300,
    "supply_fan_speed": 4600,
    "cooling_op_hours": 1234,
    "power_cycles": 465,
    "unsuccessful_burner_starts": 94,
    "num_flame_signal_low": 12,
    "burner_starts": 150,
    "ch_pump_starts": 200,
    "dhw_pump_starts": 180,
    "dhw_burner_starts": 130,
    "burner_op_hours": 5000,
    "chpump_op_hours": 4500,
    "dhwpump_op_hours": 4000,
    "dhw_burner_op_hours": 3500,
    "rp_flags": HLB(0b00000011, 0b00000011),
    "dhw_bounds": HLB(70, 30),
    "ch_bounds": HLB(75, 15),
    "max_cap_min_mod": HLB(16, 50),
    "tr_override": OTFLOAT(22.5),
    "tr_override2": OTFLOAT(22.6),
    "outside_t": OTFLOAT(17.5)
}


# Build environment whose binaries get flashed. "release" when run standalone;
# overridden with the active PIOENV when invoked as a PlatformIO extra script.
BUILD_ENV = "release"


def _release_artifact_paths(project_dir):
    """Return expected binary paths for the active build environment."""
    build_dir = os.path.join(project_dir, ".pio", "build", BUILD_ENV)
    return {
        "bootloader": os.path.join(build_dir, "bootloader.bin"),
        "partitions": os.path.join(build_dir, "partitions.bin"),
        "firmware": os.path.join(build_dir, "firmware.bin"),
    }


def _parse_partition_size(value):
    """Parse a partitions.csv offset/size field (hex, or K/M suffixed) into bytes."""
    value = value.strip()
    if value.lower().startswith("0x"):
        return int(value, 16)
    if value[-1:].upper() == "K":
        return int(value[:-1]) * 1024
    if value[-1:].upper() == "M":
        return int(value[:-1]) * 1024 * 1024
    return int(value)


def _read_partition_table(project_dir):
    """Parse partitions.csv into {name: (offset, size)} in bytes."""
    csv_path = os.path.join(project_dir, "partitions.csv")
    partitions = {}
    with open(csv_path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            fields = [p.strip() for p in line.split(",")]
            if len(fields) < 5:
                continue
            name, _ptype, _subtype, offset_str, size_str = fields[:5]
            partitions[name] = (_parse_partition_size(offset_str), _parse_partition_size(size_str))
    return partitions


def _find_platformio_executable(project_dir):
    """Resolve a usable PlatformIO CLI executable."""
    candidates = [
        shutil.which("platformio"),
        shutil.which("pio"),
    ]

    home = os.path.expanduser("~")
    candidates.append(os.path.join(home, ".platformio", "penv", "Scripts", "platformio.exe"))
    candidates.append(os.path.join(home, ".platformio", "penv", "bin", "platformio"))

    workspace_penv = os.path.join(project_dir, ".venv", "Scripts", "platformio.exe")
    candidates.append(workspace_penv)

    for candidate in candidates:
        if candidate and os.path.exists(candidate):
            return candidate
    return None


def ensure_release_build(project_dir):
    """Build firmware for the active environment if required artifacts are missing."""
    artifacts = _release_artifact_paths(project_dir)
    missing = [path for path in artifacts.values() if not os.path.exists(path)]
    if not missing:
        return True

    _warn(f"Build artifacts missing. Starting `platformio run --environment {BUILD_ENV}`...")
    pio = _find_platformio_executable(project_dir)
    if not pio:
        _err("✗ PlatformIO executable not found. Install PlatformIO or add it to PATH.")
        return False

    result = subprocess.run([pio, "run", "--environment", BUILD_ENV], cwd=project_dir)
    if result.returncode != 0:
        _err(f"✗ Build for environment '{BUILD_ENV}' failed.")
        return False

    missing_after = [path for path in artifacts.values() if not os.path.exists(path)]
    if missing_after:
        _err("✗ Build finished but artifacts are still missing:")
        for path in missing_after:
            print(f"  {path}")
        return False

    _ok(f"✓ Build for environment '{BUILD_ENV}' completed")
    return True

# USB Device IDs
TARGET_USB_VID = 0x303A
TARGET_USB_PID = 0x1001
STABLE_DEVICE_SECONDS = 4.0
DEVICE_POLL_INTERVAL_SECONDS = 0.5

# Device Network Configuration
DEVICE_IP = "4.3.2.1"
DEVICE_DATA_PORT = 25238

# Default OTthing configuration
CONFIG = {
    "slaveApp": 0,  # heat/cool
    "otMode": 1,  # master
    "enableSlave": False,
    "otDelay": 100,
    "otResponseTimeout": 1000,
    "noDhwSet": False,
    "boiler": {
        "dhwOn": True,
        "dhwTemperature": 50,
        "dhwSchedule": {"enabled": False, "entries": []},
        "dhwCtrlSource": 2,
        "overrideDhw": False,
        "coolOn": False,
        "maxModulation": 100,
        "otc": False,
        "summerMode": False,
        "dhwBlocking": False,
        "chOffTemp": 10,
        "texhaustAsFloat": False,
    },
    "heating": [
        {
            "flow": 45,
            "chOn": True,
            "flowMax": 60,
            "flowMin": 10,
            "exponent": 1.3,
            "gradient": 1.0,
            "offset": 0,
            "marker": [],
            "schedule": {"enabled": False, "entries": []},
            "roomsetpoint": {"source": 0, "temp": 21},
            "roomtemp": {"source": 1},
            "overrideFlow": False,
            "overrideOn": False,
            "roomComp": {"enabled": False, "p": 1.0, "i": 0.5, "boost": 1.0},
            "enableHyst": False,
            "hysteresis": 0.5,
            "curveMode": 0,
            "minSuspend": False,
            "minSuspHyst": 0.2,
            "suspOffset": 0.0,
            "outsideSuspend": {
                "type": 1,
                "hysteresis": 0.2,
                "offset": 0.0
            },
            "returnLimit": {
                "source": 1,
                "deltaT": 0.0
            }
        },
        {
            "flow": 30,
            "chOn": False,
            "flowMax": 40,
            "flowMin": 10,
            "exponent": 1.3,
            "gradient": 1.0,
            "offset": 0,
            "marker": [],
            "schedule": {"enabled": False, "entries": []},
            "roomsetpoint": {"source": 0, "temp": 21},
            "roomtemp": {"source": 1},
            "overrideFlow": False,
            "overrideOn": False,
            "roomComp": {"enabled": False, "p": 1.0, "i": 0.0, "boost": 1.0},
            "enableHyst": False,
            "hysteresis": 0.5,
            "curveMode": 0,
            "minSuspend": False,
            "minSuspHyst": 0.2,
            "suspOffset": 0.0,
            "outsideSuspend": {
                "type": 1,
                "hysteresis": 0.2,
                "offset": 0.0
            },
            "returnLimit": {
                "source": 1,
                "deltaT": 0.0
            }
        },
    ],
    "vent": {
        "ventEnable": False,
        "openBypass": False,
        "autoBypass": False,
        "freeVentEnable": False,
        "setpoint": 3,
    },
    "outsideTemp": {"source": 1, "apikey": None, "lat": 49.4771, "lon": 10.9887, "interval": 300},
    "mqtt": {"host": "", "port": 1883, "user": "", "pass": "", "tls": False, "keepAlive": 15},
    "masterMemberId": 8,
    "timezone": 3600,
    "hostname": "otthing",
    "haPrefix": "homeassistant",
    "aux": [{"mode": 4, "digitalRole": 0}, {"mode": 0, "digitalRole": 0}],  # DQ: 1wire, DI: not used
}

def get_target_port():
    """Find the OTthing device on USB by VID/PID."""
    from serial.tools import list_ports

    for d in list_ports.comports():
        if (d.vid == TARGET_USB_VID) and (d.pid == TARGET_USB_PID):
            return d.device
    return None


def wait_for_stable_target_port(stable_seconds=STABLE_DEVICE_SECONDS):
    """
    Wait for USB device to appear, then return immediately.
    Returns the port name as soon as it is present.
    """
    last_port = None

    _act(
        f"Waiting for USB device VID:PID {TARGET_USB_VID:04X}:{TARGET_USB_PID:04X}... (Ctrl+C to stop)"
    )

    while True:
        port = get_target_port()

        if port is None:
            if last_port is not None:
                _act("Device disappeared, waiting for it to re-appear...")
            last_port = None
            time.sleep(DEVICE_POLL_INTERVAL_SECONDS)
            continue

        _act(f"Device {port} present. Starting upload.")
        return port

def create_nvs_bin(hw_major: int, hw_minor: int, output_bin_path: str):
    # Lazy import: not needed for normal builds when used as a PIO extra script.
    try:
        from esp_idf_nvs_partition_gen import nvs_partition_gen
    except ImportError as exc:
        raise RuntimeError(
            "Missing package 'esp-idf-nvs-partition-gen'. "
            "Install it into this Python environment with: "
            "pip install esp-idf-nvs-partition-gen"
        ) from exc

    csv_content = (
        "key,type,encoding,value\n"
        "hw_info,namespace,,\n"
        f"major,data,u8,{hw_major}\n"
        f"minor,data,u8,{hw_minor}\n"
    )

    with tempfile.NamedTemporaryFile(mode="w", suffix=".csv", delete=False) as tmp_csv:
        tmp_csv.write(csv_content)
        tmp_csv_path = tmp_csv.name

    try:
        args = SimpleNamespace(
            input=tmp_csv_path,
            output=output_bin_path,
            size="0x5000",
            version=2,
            outdir=os.getcwd()
        )
        nvs_partition_gen.generate(args)
    finally:
        if os.path.exists(tmp_csv_path):
            os.remove(tmp_csv_path)

def upload_firmware(port, project_dir):
    """
    Upload bootloader, firmware, and partitions to device using esptool.
    Reads chip info (type, MAC) before programming and returns it.

    Assumes firmware has already been built in .pio/build/<BUILD_ENV>/

    Args:
        port: Serial port (e.g., 'COM3')
        project_dir: Project directory containing .pio/build/<BUILD_ENV>/

    Returns:
        dict with keys 'chip', 'mac' on success, or None on failure.
    """
    # Paths to build artifacts
    artifacts = _release_artifact_paths(project_dir)
    bootloader_path = artifacts["bootloader"]
    partition_path = artifacts["partitions"]
    firmware_path = artifacts["firmware"]
    nvs_bin_path = "nvs_hw_info.bin"
    hw_major, hw_minor = _get_hardware_version(project_dir)
    hardware_version = f"{hw_major}.{hw_minor}"
    create_nvs_bin(hw_major=hw_major, hw_minor=hw_minor, output_bin_path=nvs_bin_path)

    # Check if all binaries exist
    if not all(os.path.exists(p) for p in [bootloader_path, partition_path, firmware_path, nvs_bin_path]):
        if not ensure_release_build(project_dir):
            _err("✗ Build artifacts not found at:")
            print(f"  {bootloader_path}")
            print(f"  {partition_path}")
            print(f"  {firmware_path}")
            print(f"  {nvs_bin_path}")
            print(f"\nRun: pio run -e {BUILD_ENV}")
            return None

    print(f"\n=== Uploading firmware to {port} ===")

    try:
        import esptool
        from esptool.logger import log

        esp = esptool.cmds.detect_chip(port=port)
        esp = esp.run_stub()
        try:
            chip_desc = esp.get_chip_description()
            mac = ":".join(f"{b:02x}" for b in esp.read_mac("BASE_MAC"))
            print(f"Chip : {chip_desc}")
            print(f"MAC  : {mac}")
            print(f"HW   : {hardware_version}")

            # Erase only NVS and LittleFS partitions so old config/data can't survive reprogramming
            partitions = _read_partition_table(project_dir)
            for part_name in ("nvs", "spiffs"):
                if part_name in partitions:
                    offset, size = partitions[part_name]
                    print(f"Erasing '{part_name}' partition (offset=0x{offset:x}, size={size} bytes)...")
                    esptool.cmds.erase_region(esp, offset, size)
                else:
                    _warn(f"⚠ Partition '{part_name}' not found in partitions.csv, skipping erase")

            print("Writing bootloader, partition table, and firmware...")
            log.set_verbosity("compact")
            try:
                esptool.cmds.write_flash(
                    esp,
                    [
                        (0x0,     bootloader_path),
                        (0x8000,  partition_path),
                        (0x9000,  nvs_bin_path),
                        (0x10000, firmware_path),
                    ],
                )
            finally:
                log.set_verbosity("auto")
            _ok("✓ Firmware uploaded successfully")
        finally:
            esp._port.close()

        return {"chip": chip_desc, "mac": mac, "hardware_version": hardware_version}
    except Exception as e:
        _err(f"✗ Upload failed: {e}")
        _warn("Restarting programming cycle from device detection...")
        return None


def send_test_data(host):
    """Post TESTDATA as JSON and require HTTP 200 before stream verification."""
    import requests

    endpoint = f"http://{host}/setslavedata"
    print(f"\n=== Sending slave test data to {endpoint} ===")
    try:
        response = requests.post(endpoint, json=TESTDATA, timeout=5, allow_redirects=False)
    except requests.exceptions.RequestException as exc:
        _err(f"Slave test data upload failed: {exc}")
        return False

    print(f"Response: {response.status_code}")
    if response.status_code != 200:
        _err(f"Slave test data upload failed: expected HTTP 200, got {response.status_code}")
        return False

    _ok("Slave test data uploaded successfully")
    return True


def verify_tcp_stream(host, port, max_cycles=20, connect_timeout=30, read_timeout=10):
    """Connect to a TCP/IP port and verify OT event lines cycling T→S→P→B."""
    import re

    line_pattern = re.compile(r"^[TSPBtspb][0-9A-Fa-f]{8}$")
    sequence = ["T", "S", "P", "B"]
    max_lines = max_cycles * len(sequence)
    print(f"\n=== Verifying TCP/IP stream on {host}:{port} ({max_cycles} cycles) ===")

    deadline = time.time() + connect_timeout
    sock = None
    while time.time() < deadline:
        try:
            sock = socket.create_connection((host, port), timeout=connect_timeout)
            break
        except OSError as exc:
            print(f"Waiting for TCP/IP port {host}:{port}... ({exc})")
            time.sleep(1)

    if sock is None:
        _err(f"✗ Could not connect to {host}:{port} within {connect_timeout}s")
        return False

    with sock:
        sock.settimeout(read_timeout)
        try:
            with sock.makefile("r", encoding="utf-8", newline="\n") as stream:
                lines_read = 0
                seq_idx = None
                last_t_hex = None  # hex from last T message, expect S to match
                last_p_hex = None  # hex from last P message, expect B to match
                for _ in range(max_lines):
                    line = stream.readline()
                    if not line:
                        break
                    line = line.strip()
                    if not line:
                        continue
                    lines_read += 1
                    print(f"TCP[{lines_read}]: {line}")
                    if not line_pattern.match(line):
                        _err(f"✗ Invalid line format: '{line}'. Expected T/S/P/B + 8 hex digits.")
                        return False
                    prefix = line[0].upper()
                    hex_val = line[1:]
                    if seq_idx is None:
                        # Accept any starting position in the cycle
                        seq_idx = sequence.index(prefix) if prefix in sequence else None
                        if seq_idx is None:
                            _err(f"✗ Unexpected prefix '{prefix}', expected one of {sequence}.")
                            return False
                    else:
                        expected_idx = (seq_idx + 1) % len(sequence)
                        if prefix != sequence[expected_idx]:
                            _err(f"✗ Expected '{sequence[expected_idx]}' in T→S→P→B sequence, got '{prefix}'.")
                            return False
                        seq_idx = expected_idx

                    # Cross-message hex matching
                    if prefix == "T":
                        last_t_hex = hex_val
                    elif prefix == "S":
                        if last_t_hex is not None and hex_val != last_t_hex:
                            _err(f"✗ S hex '{hex_val}' does not match preceding T hex '{last_t_hex}'.")
                            return False
                        last_t_hex = None
                    elif prefix == "P":
                        last_p_hex = hex_val
                    elif prefix == "B":
                        if last_p_hex is not None and hex_val != last_p_hex:
                            _err(f"✗ B hex '{hex_val}' does not match preceding P hex '{last_p_hex}'.")
                            return False
                        last_p_hex = None

                if lines_read < max_lines:
                    _err(f"✗ Only received {lines_read}/{max_lines} lines ({lines_read // len(sequence)}/{max_cycles} complete cycles).")
                    return False

        except OSError as exc:
            _err(f"✗ TCP/IP read failed: {exc}")
            return False

    _ok("✓ TCP/IP stream verified")
    return True


def verify_http_page(host, port=80, connect_timeout=30, read_timeout=40):
    """Open an HTTP connection and verify a valid HTML page is returned."""
    print(f"\n=== Verifying HTTP page on http://{host}:{port}/ ===")
    deadline = time.time() + connect_timeout

    while time.time() < deadline:
        try:
            with socket.create_connection((host, port), timeout=connect_timeout) as sock:
                sock.settimeout(read_timeout)
                request = (
                    f"GET / HTTP/1.0\r\n"
                    f"Host: {host}\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                )
                sock.sendall(request.encode("ascii"))

                # Read the full response until connection closes
                response = b""
                while True:
                    try:
                        chunk = sock.recv(4096)
                    except OSError:
                        break
                    if not chunk:
                        break
                    response += chunk

                content = response.decode("utf-8", errors="replace")
                if "HTTP/" not in content:
                    _err("✗ Invalid HTTP response")
                    return False

                status_line = content.splitlines()[0] if content.splitlines() else ""
                print(f"HTTP status: {status_line}")
                if "200" not in status_line:
                    _err("✗ Non-OK HTTP status")
                    return False

                body_start = response.find(b"\r\n\r\n")
                headers = response[:body_start].decode("utf-8", errors="replace") if body_start >= 0 else ""
                body = response[body_start + 4:] if body_start >= 0 else b""

                print(f"Body size: {len(body)} bytes, headers: {headers[:200].strip()}")

                if not body:
                    _err("✗ Response body is empty")
                    return False

                # Handle gzip-encoded response — detect by magic bytes since ESP32
                # often omits Content-Encoding: gzip header
                is_gzip = ("content-encoding: gzip" in headers.lower()) or body[:2] == b"\x1f\x8b"
                if is_gzip:
                    import gzip
                    try:
                        body = gzip.decompress(body)
                    except Exception as exc:
                        _err(f"✗ Failed to decompress gzip body: {exc}")
                        return False

                if b"<html" not in body.lower() and b"<!doctype" not in body.lower():
                    _err("✗ Response body does not contain valid HTML")
                    return False

                _ok("✓ HTTP page verified")
                return True
        except OSError as exc:
            print(f"Waiting for HTTP port {host}:{port}... ({exc})")
            time.sleep(1)

    _err(f"✗ Could not connect to HTTP server on {host}:{port} within {connect_timeout}s")
    return False


def _parse_wifi_interfaces(output):
    """Split `netsh wlan show interfaces` output into per-interface field dicts."""
    interfaces = []
    current = {}
    for raw_line in output.splitlines():
        line = raw_line.strip()
        if not line:
            if current:
                interfaces.append(current)
                current = {}
            continue
        if ":" in line:
            key, _, value = line.partition(":")
            key = key.strip()
            value = value.strip()
            if key == "Name":
                if current:
                    interfaces.append(current)
                current = {"Name": value}
            elif current:
                current[key] = value
    if current:
        interfaces.append(current)
    return interfaces


def _query_netsh_wlan_status():
    """Return list of WiFi interface field dicts as reported by netsh (SSID/status).

    Note: netsh can silently omit data for some adapters when Windows Location
    Services are disabled, so this must not be used to enumerate interfaces.
    """
    result = subprocess.run(
        ["cmd", "/c", "netsh wlan show interfaces"],
        capture_output=True, text=True, encoding="cp850", errors="replace"
    )
    return _parse_wifi_interfaces(result.stdout)


def list_wifi_interfaces():
    """Return list of WiFi adapter names via PowerShell (unaffected by netsh's
    Location-Services dependent output, which can silently hide adapters)."""
    ps_cmd = (
        "Get-NetAdapter | Where-Object { $_.PhysicalMediaType -like '*802.11*' "
        "-or $_.MediaType -like '*802.11*' } | Select-Object -ExpandProperty Name"
    )
    result = subprocess.run(
        ["powershell", "-NoProfile", "-Command", ps_cmd],
        capture_output=True, text=True
    )
    return [{"Name": name.strip()} for name in result.stdout.splitlines() if name.strip()]


def prompt_wifi_interface():
    """If multiple WiFi interfaces exist, ask the user which one to use."""
    names = [i.get("Name") for i in list_wifi_interfaces() if i.get("Name")]
    if len(names) <= 1:
        return names[0] if names else None

    print("Multiple WiFi interfaces detected:")
    for idx, name in enumerate(names, 1):
        print(f"  {idx}. {name}")
    while True:
        choice = input(f"Select interface to use [1-{len(names)}]: ").strip()
        if choice.isdigit() and 1 <= int(choice) <= len(names):
            return names[int(choice) - 1]
        print("Invalid selection, try again.")

def disconnect_wifi(profile="OTthing", interface=None):
    target = f" on interface {interface}" if interface else ""
    print(f"Disconnecting from WiFi (profile: {profile}){target}...")
    cmd = f'netsh wlan disconnect'
    if interface:
        cmd += f' interface="{interface}"'
    result = subprocess.run(["cmd", "/c", cmd], capture_output=True, text=True)
    if result.stdout.strip():
        print(result.stdout.strip())
    if result.returncode != 0:
        print(result.stderr.strip())
        return False
    return True

def connect_to_otthing_wifi(profile="OTthing", timeout=20, retries=3, interface=None):
    def _netsh_connect():
        target = f" on interface {interface}" if interface else ""
        print(f"Connecting to OTthing WiFi (profile: {profile}){target}...")
        cmd = f'netsh wlan connect name="{profile}"'
        if interface:
            cmd += f' interface="{interface}"'
        result = subprocess.run(["cmd", "/c", cmd], capture_output=True, text=True)
        if result.stdout.strip():
            print(result.stdout.strip())
        if result.returncode != 0:
            print(result.stderr.strip())
            return False
        return True

    for attempt in range(1, retries + 1):
        if not _netsh_connect():
            return False

        wait = 8 if attempt == 1 else 5
        associated = False
        for remaining in range(wait, 0, -1):
            all_interfaces = _query_netsh_wlan_status()
            if interface:
                selected = next((i for i in all_interfaces if i.get("Name") == interface), None)
            else:
                selected = next(
                    (i for i in all_interfaces if i.get("SSID", "").casefold() == profile.casefold()),
                    all_interfaces[0] if all_interfaces else None,
                )

            state = selected.get("State", selected.get("Status", "?")) if selected else "?"
            ssid = selected.get("SSID", "?") if selected else "?"
            print(f"  [{remaining:2d}s] State: {state} | SSID: {ssid}")
            if ssid.casefold() == profile.casefold():
                print(f"  WiFi associated after {wait - remaining + 1}s")
                associated = True
                break
            time.sleep(1)

        if not associated:
            _warn(f"  WiFi not associated after attempt {attempt}/{retries}, retrying netsh...")
            continue

        # Probe the device IP to confirm the WiFi link is up
        deadline = time.time() + timeout
        connected = False
        while time.time() < deadline:
            try:
                with socket.create_connection((DEVICE_IP, 80), timeout=5):
                    _ok(f"✓ Connected to WiFi profile {profile} (device reachable at {DEVICE_IP})")
                    connected = True
                    break
            except OSError:
                time.sleep(1)

        if connected:
            return True

        _warn(f"⚠ Device not reachable at {DEVICE_IP} after attempt {attempt}/{retries}, retrying netsh...")

    _err(f"✗ OTthing WiFi did not become connected after {retries} attempt(s)")
    return False


def configure_device():
    """
    Configure device after firmware upload.
    Uses DEVICE_IP for web interface connection.

    Returns:
        bool: True on success, False on failure.
    """
    import requests
    
    print(f"\n=== Configuring device ===")
    
    # Send configuration
    try:
        config_endpoint = f"http://{DEVICE_IP}/config"
        print(f"Sending config to {config_endpoint}...")
        response = requests.post(config_endpoint, json=CONFIG, timeout=5)
        print(f"Response: {response.status_code}")
        
        # Verify configuration
        time.sleep(1)
        response = requests.get(config_endpoint, timeout=3)
        conf = response.json()
        
        # Compare sent vs received
        import json
        if conf == CONFIG:
            _ok("✓ Configuration verified - device matches sent config")
        else:
            _warn("⚠ Configuration mismatch detected:")
            print("Sent:")
            print(json.dumps(CONFIG, indent=2))
            print("\nReceived:")
            print(json.dumps(conf, indent=2))
        
        _ok("✓ Device configured successfully")
        return True
    except Exception as e:
        _err(f"✗ Configuration failed: {e}")
        return False


def wait_for_device_disconnect():
    """
    Wait for the USB device to be disconnected.
    """
    _act("Waiting for device to disconnect...")
    
    while True:
        port = get_target_port()
        if port is None:
            _ok("✓ Device disconnected")
            return
        time.sleep(DEVICE_POLL_INTERVAL_SECONDS)


def _get_firmware_version(project_dir):
    """Read custom_version from platformio.ini."""
    ini_path = os.path.join(project_dir, "platformio.ini")
    try:
        import configparser
        cfg = configparser.ConfigParser()
        cfg.read(ini_path)
        return cfg.get("env", "custom_version", fallback="unknown").strip()
    except Exception:
        return "unknown"


def _get_hardware_version(project_dir):
    """Read and validate custom_hardware_version from platformio.ini."""
    import configparser

    ini_path = os.path.join(project_dir, "platformio.ini")
    cfg = configparser.ConfigParser()
    if not cfg.read(ini_path):
        raise RuntimeError(f"Unable to read PlatformIO configuration: {ini_path}")

    value = cfg.get("env", "custom_hardware_version", fallback="").strip()
    parts = value.split(".")
    if len(parts) != 2 or not all(part.isdigit() for part in parts):
        raise RuntimeError(
            "custom_hardware_version in platformio.ini must use MAJOR.MINOR "
            f"with decimal integers, got: {value!r}"
        )

    major, minor = (int(part) for part in parts)
    if not all(0 <= part <= 255 for part in (major, minor)):
        raise RuntimeError(
            "custom_hardware_version components must fit into NVS u8 values "
            f"(0..255), got: {value!r}"
        )
    return major, minor


def _log_device(project_dir, device_info):
    """Append one-line device entry to devicelist.txt if MAC is not already present."""
    import datetime
    import re

    mac = device_info["mac"].lower()
    version = _get_firmware_version(project_dir)
    timestamp = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    line = (
        f"{timestamp}  "
        f"chip={device_info['chip']}  "
        f"mac={mac}  "
        f"hw={device_info['hardware_version']}  "
        f"fw={version}\n"
    )
    log_path = os.path.join(project_dir, "devicelist.txt")

    # Skip duplicate MAC entries while still allowing the file to be created.
    if os.path.exists(log_path):
        with open(log_path, "r", encoding="utf-8", errors="replace") as f:
            existing = f.read().lower()
        existing_macs = set(re.findall(r"\bmac=([0-9a-f]{2}(?::[0-9a-f]{2}){5})\b", existing))
        if mac in existing_macs:
            _warn(f"⚠ MAC already present in devicelist.txt, skipping log entry: {mac}")
            return

    with open(log_path, "a", encoding="utf-8") as f:
        f.write(line)
    _ok(f"✓ Logged to devicelist.txt: {line.strip()}")


def batch_upload(project_dir):
    """
    Continuous batch upload loop.
    
    Detects stable USB connections and uploads firmware to each device.
    Press Ctrl+C to stop.
    """
    print("\n=== Batch firmware upload mode ===")
    _act("Connect devices one at a time. Each will be programmed automatically.\n")

    # Open the device web UI once at startup; keep reusing the same tab/window.
    config_url = f"http://{DEVICE_IP}"
    print(f"Opening {config_url} (once at startup)...")
    webbrowser.open(config_url)

    wifi_interface = prompt_wifi_interface()

    upload_count = 0
    failure_count = 0
    
    while True:
        try:
            stable_port = wait_for_stable_target_port()
        except KeyboardInterrupt:
            print(f"\n\nBatch mode stopped. Programmed {upload_count} device(s), {failure_count} failure(s).")
            break

        disconnect_wifi(interface=wifi_interface)
        # Upload firmware
        device_info = upload_firmware(stable_port, project_dir)
        if device_info:
            upload_count += 1

            # resset device by toggling DTR
            with serial.Serial(stable_port) as port:
                time.sleep(.20)

            time.sleep(2)

            if not connect_to_otthing_wifi(interface=wifi_interface):
                failure_count += 1
            elif not send_test_data(DEVICE_IP):
                failure_count += 1
            elif not verify_tcp_stream(DEVICE_IP, DEVICE_DATA_PORT):
                failure_count += 1
            elif not verify_http_page(DEVICE_IP, 80):
                failure_count += 1
            else:
                # Attempt configuration
                if not configure_device():
                    failure_count += 1
                else:
                    # Log device info
                    _log_device(project_dir, device_info)
                    _ok("\n" + "=" * 50)
                    _ok(f"  ✓  DEVICE #{upload_count} COMPLETE — ALL STEPS PASSED")
                    _ok("=" * 50 + "\n")
                    if winsound:
                        winsound.Beep(800, 100)
                        winsound.Beep(1200, 100)
                        winsound.Beep(1600, 100)
        else:
            failure_count += 1
            time.sleep(1)
            continue
        
        # Wait for next device
        _act("Connect the next one...")
        wait_for_device_disconnect()
        time.sleep(1)


if __name__ == "__main__":
    import os
    
    # Script lives in tools/, so project root is one level up.
    project_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    
    try:
        batch_upload(project_dir)
    except KeyboardInterrupt:
        print("\nBatch upload cancelled.")
else:
    Import("env")
    BUILD_ENV = env["PIOENV"]
    project_dir = env.subst("$PROJECT_DIR")

    def run_batch_upload(source, target, env):
        script_path = os.path.join(project_dir, "tools", "production.py")
        uv_exe = shutil.which("uv") or "uv"
        if sys.platform == "win32":
            subprocess.Popen(
                [uv_exe, "run", script_path],
                cwd=project_dir,
                creationflags=subprocess.CREATE_NEW_CONSOLE,
            )
        else:
            subprocess.Popen([uv_exe, "run", script_path], cwd=project_dir)

    env.AddCustomTarget(
        name="production-upload",
        dependencies="buildprog",
        actions=run_batch_upload,
        title="Production Upload",
        description="Build and start continuous production device programming",
    )

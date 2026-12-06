import argparse
from dataclasses import dataclass
import select
import time
from opentherm import *


@dataclass(frozen=True)
class MasterEntry:
    msg_id: Ids | int
    data: int
    direction: MessageTypes  # MessageTypes.READ_DATA or MessageTypes.WRITE_DATA


SEND_INTERVAL_S = 0.8

entries: list[MasterEntry] = [
    MasterEntry(Ids.MASTER_SLAVE_STATUS, 0x0300, MessageTypes.READ_DATA),
    MasterEntry(Ids.CONTROL_SETPOINT, encode_f8_8(55.0), MessageTypes.WRITE_DATA),
    MasterEntry(Ids.MASTER_CONFIGURATION, 0x0000, MessageTypes.WRITE_DATA),
    MasterEntry(Ids.SLAVE_CONFIGURATION, 0x0000, MessageTypes.READ_DATA),
    MasterEntry(Ids.ASF_FLAGS_OEM_FAULT_CODE, 0x0000, MessageTypes.READ_DATA),
    MasterEntry(Ids.MAX_REL_MOD_LEVEL, encode_f8_8(100.0), MessageTypes.WRITE_DATA),
    MasterEntry(Ids.ROOM_SETPOINT, encode_f8_8(21.0), MessageTypes.WRITE_DATA),
    MasterEntry(Ids.ROOM_TEMPERATURE, encode_f8_8(20.5), MessageTypes.WRITE_DATA),
    MasterEntry(Ids.REL_MOD_LEVEL, 0x0000, MessageTypes.READ_DATA),
    MasterEntry(Ids.BOILER_WATER_TEMPERATURE, 0x0000, MessageTypes.READ_DATA),
    MasterEntry(Ids.DHW_TEMPERATURE, 0x0000, MessageTypes.READ_DATA),
    MasterEntry(Ids.OUTSIDE_TEMPERATURE, 0x0000, MessageTypes.READ_DATA),
    MasterEntry(Ids.RETURN_WATER_TEMPERATURE, 0x0000, MessageTypes.READ_DATA),
    MasterEntry(Ids.DHW_SETPOINT, encode_f8_8(50.0), MessageTypes.WRITE_DATA),
]

ap = argparse.ArgumentParser(description="OpenTherm master emulator")
ap.add_argument(
    "--device",
    default="ot2.fritz.box",
    help=f"OTThing host or host:port (default: ot2.fritz.box, port {DEFAULT_PORT})",
)
args = ap.parse_args()

try:
    sock = create_connection(args.device, timeout=5.0)
except ValueError as exc:
    ap.error(str(exc))

buffer = bytearray()
idx = 0
next_send = time.monotonic()

while True:
    now = time.monotonic()
    if now >= next_send:
        entry = entries[idx]
        send(sock, "T", entry.direction, entry.msg_id, entry.data)
        idx = (idx + 1) % len(entries)
        next_send = now + SEND_INTERVAL_S

    wait = max(0.0, next_send - time.monotonic())
    readable, _, _ = select.select([sock], [], [], wait)
    if readable:
        chunk = sock.recv(128)
        if not chunk:
            break
        buffer.extend(chunk)
        while (newline_idx := buffer.find(b"\n")) != -1:
            raw_line = bytes(buffer[:newline_idx])
            del buffer[: newline_idx + 1]
            parsed = parse_line(raw_line)
            if parsed is None:
                continue
            source, _, mt, _, msg_id, data = parsed
            print_message(source, mt, msg_id, data)

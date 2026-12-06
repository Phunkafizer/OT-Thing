import argparse
import opentherm
from opentherm import *
import time

ap = argparse.ArgumentParser(description="OpenTherm boiler emulator")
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

readvalues = {
    Ids.REL_MOD_LEVEL: 0x0013,
    Ids.RETURN_WATER_TEMPERATURE: encode_f8_8(59.8),
    Ids.REMOTE_OVERRIDE_ROOM_SETPOINT: 0x0000,
    Ids.DHW_TEMPERATURE: encode_f8_8(50.0),
    Ids.OUTSIDE_TEMPERATURE: encode_f8_8(3.0),
    Ids.BOILER_WATER_TEMPERATURE: encode_f8_8(55.5),
    Ids.MASTER_SLAVE_STATUS: 0x0002,
    Ids.ASF_FLAGS_OEM_FAULT_CODE: 0x0000,
    Ids.MAX_BOILER_CAPACITY_MIN_MOD_LEVEL: 17<<8 | 20,
    Ids.REMOTE_PARAMETER_TRANSFER_ENABLE_FLAGS: 0x0000,
    Ids.SLAVE_CONFIGURATION: 1<<0 | 1<<5,
    Ids.SLAVE_PROD_VERSION: 0x0100,
    Ids.NUMBER_OF_TRANSPARENT_SLAVE_PARAMETERS: 0x0000,
    Ids.SIZE_OF_FAULT_BUFFER: 0x0000,
}

# missing IDs will be replied with UNKNOWN_DATA_ID
writevalues = {
    Ids.CONTROL_SETPOINT: 0x0000,
    #Ids.ROOM_TEMPERATURE: 0x0000,
    #Ids.ROOM_SETPOINT: 0x0000,
    Ids.MAX_REL_MOD_LEVEL: 0x0000,
    Ids.MASTER_CONFIGURATION: 0x0000,
    Ids.MASTER_PROD_VERSION: 0x0000,
    Ids.MASTER_OT_VERSION: 0x0000,
}

while True:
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

        source, message, mt, raw_id, msg_id, data = parsed
        print_message(source, mt, msg_id, data)

        if source == "T":
            time.sleep(0.15)
            msg = Message.from_word(message)
            if isinstance(msg, FlowTemperature):
                reply = msg.build_reply(59.8)

            if mt == opentherm.MessageTypes.WRITE_DATA:
                if msg_id in writevalues:
                    send(sock, "B", opentherm.MessageTypes.WRITE_ACK, msg_id, data)
                    if writevalues[msg_id] != data:
                        print(f"Changed {writevalues[msg_id]:04X} -> {data:04X}")
                        writevalues[msg_id] = data
                else:
                    send(sock, "B", opentherm.MessageTypes.UNKNOWN_DATA_ID, raw_id, 0)

            elif mt == opentherm.MessageTypes.READ_DATA:
                if msg_id in readvalues:
                    send(sock, "B", opentherm.MessageTypes.READ_ACK, msg_id, readvalues[msg_id])
                else:
                    send(sock, "B", opentherm.MessageTypes.UNKNOWN_DATA_ID, raw_id, 0)
                    
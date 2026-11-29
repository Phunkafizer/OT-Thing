import opentherm
from opentherm import *
import socket
import time

sock = socket.create_connection(("ot2.fritz.box", 25238), timeout=5.0)
buffer = bytearray()

def print_message(source: str, mt: MessageTypes, id: Ids | int, data: int) -> None:
    if isinstance(id, Ids):
        data_str = id.get_data_string(data)
    else:
        data_str = f"{data:04X}"
    print(f"{source} {str(mt):16} ID: {id}, data: {data_str}")

def send(direction: str, mt: MessageTypes, msg_id: Ids | int, data: int) -> None:
    raw_id = msg_id if isinstance(msg_id, int) else msg_id.id
    payload = ((mt & 0x7) << 28) | ((raw_id & 0xFFF) << 16) | (data & 0xFFFF)
    ones = payload.bit_count()
    parity = ones & 1
    word = (parity << 31) | payload
    text = f"{direction}{word:08X}\n"
    sock.sendall(text.encode("utf-8"))
    print_message(direction, mt, msg_id, data)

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
    buffer.extend(chunk)
    while (newline_idx := buffer.find(b"\n")) != -1:
        raw_line = bytes(buffer[:newline_idx])
        del buffer[: newline_idx + 1]
        text = raw_line.decode("utf-8", errors="replace").rstrip("\r")

        source = text[0]
        message = int(text[1:], 16)

        mt = MessageTypes((message >> 28) & 0x07)
        raw_id = (message >> 16) & 0xFF
        id = Ids.from_id(raw_id) # message id
        data = message & 0xFFFF # message data

        print_message(source, mt, id, data)

        if source == "T":
            time.sleep(0.15)
            msg = Message.from_word(message)
            if isinstance(msg, FlowTemperature):
                reply = msg.build_reply(59.8)

            if mt == opentherm.MessageTypes.WRITE_DATA:
                if id in writevalues:
                    send("B", opentherm.MessageTypes.WRITE_ACK, id, data)
                    if writevalues[id] != data:
                        print(f"Changed {writevalues[id]:04X} -> {data:04X}")
                        writevalues[id] = data
                else:
                    send("B", opentherm.MessageTypes.UNKNOWN_DATA_ID, raw_id, 0)

            elif mt == opentherm.MessageTypes.READ_DATA:
                if id in readvalues:
                    send("B", opentherm.MessageTypes.READ_ACK, id, readvalues[id])
                else:
                    send("B", opentherm.MessageTypes.UNKNOWN_DATA_ID, raw_id, 0)
                    
from enum import IntEnum, Enum
from dataclasses import dataclass
import inspect
import socket

DEFAULT_PORT = 25238


def parse_device(device: str, default_port: int = DEFAULT_PORT) -> tuple[str, int]:
    if device.startswith("["):
        host, sep, rest = device[1:].partition("]")
        if not sep:
            raise ValueError(f"Invalid device address: {device}")
        if rest.startswith(":"):
            return host, int(rest[1:])
        if rest:
            raise ValueError(f"Invalid device address: {device}")
        return host, default_port
    if device.count(":") == 1:
        host, port_str = device.rsplit(":", 1)
        return host, int(port_str)
    return device, default_port


def create_connection(
    device: str,
    timeout: float = 5.0,
    default_port: int = DEFAULT_PORT,
) -> socket.socket:
    host, port = parse_device(device, default_port=default_port)
    return socket.create_connection((host, port), timeout=timeout)


class MessageTypes(IntEnum):
    READ_DATA = 0
    WRITE_DATA = 1
    INVALID_DATA = 2
    RESERVED = 3
    READ_ACK = 4
    WRITE_ACK = 5
    DATA_INVALID = 6
    UNKNOWN_DATA_ID = 7

    def __str__(self) -> str:
        return self.name

class Access(IntEnum):
    R = 0
    W = 1
    RW = 2

@dataclass(frozen=True)
class IdSpec:
    id: int
    name: str
    access: Access
    data_type: str = ""
    # Später leicht erweiterbar, z. B.:
    # data_type: str = ""
    unit: str = ""

class Ids(Enum):
    MASTER_SLAVE_STATUS = IdSpec(0, "Master/slave status", Access.R)
    CONTROL_SETPOINT = IdSpec(1, "Control setpoint (Tset)", Access.W, "f8.8", "°C")
    MASTER_CONFIGURATION = IdSpec(2, "Master configuration", Access.W)
    SLAVE_CONFIGURATION = IdSpec(3, "Slave configuration", Access.R)
    REMOTE_REQUEST = IdSpec(4, "Remote request", Access.W)
    ASF_FLAGS_OEM_FAULT_CODE = IdSpec(5, "ASF flags / OEM fault code", Access.R)
    REMOTE_PARAMETER_TRANSFER_ENABLE_FLAGS = IdSpec(6, "Remote-parameter transfer-enable flags", Access.R)
    COOLING_CONTROL_SIGNAL = IdSpec(7, "Cooling control signal", Access.W, "f8.8", "%")
    CONTROL_SETPOINT_CH2 = IdSpec(8, "Control setpoint 2 (TsetCH2)", Access.W, "f8.8", "°C")
    REMOTE_OVERRIDE_ROOM_SETPOINT = IdSpec(9, "Remote override room setpoint", Access.R)
    NUMBER_OF_TRANSPARENT_SLAVE_PARAMETERS = IdSpec(10, "Number of transparent slave parameters", Access.R)
    TSP_ENTRY = IdSpec(11, "TSP index/value", Access.RW)
    SIZE_OF_FAULT_BUFFER = IdSpec(12, "Size of fault buffer", Access.R)
    FHB_ENTRY = IdSpec(13, "FHB entry index/value", Access.R)
    MAX_REL_MOD_LEVEL = IdSpec(14, "Maximum relative modulation level setting", Access.W)
    MAX_BOILER_CAPACITY_MIN_MOD_LEVEL = IdSpec(15, "Max boiler capacity & min modulation level", Access.R)
    ROOM_SETPOINT = IdSpec(16, "Room setpoint", Access.W, "f8.8", "°C")
    REL_MOD_LEVEL = IdSpec(17, "Relative modulation level", Access.R)
    CH_WATER_PRESSURE = IdSpec(18, "CH water pressure", Access.R)
    DHW_FLOW_RATE = IdSpec(19, "DHW flow rate", Access.R)
    DAY_TIME = IdSpec(20, "Day of week & time of day", Access.RW)
    DATE = IdSpec(21, "Date", Access.RW)
    YEAR = IdSpec(22, "Year", Access.RW)
    ROOM_SETPOINT_CH2 = IdSpec(23, "Room setpoint CH2", Access.W, "f8.8", "°C")
    ROOM_TEMPERATURE = IdSpec(24, "Room temperature", Access.W, "f8.8", "°C")
    BOILER_WATER_TEMPERATURE = IdSpec(25, "Boiler water temperature", Access.R, "f8.8", "°C")
    DHW_TEMPERATURE = IdSpec(26, "DHW temperature", Access.R, "f8.8", "°C")
    OUTSIDE_TEMPERATURE = IdSpec(27, "Outside temperature", Access.R, "f8.8", "°C")
    RETURN_WATER_TEMPERATURE = IdSpec(28, "Return water temperature", Access.R, "f8.8", "°C")
    SOLAR_STORAGE_TEMPERATURE = IdSpec(29, "Solar storage temperature", Access.R, "f8.8", "°C")
    SOLAR_COLLECTOR_TEMPERATURE = IdSpec(30, "Solar collector temperature", Access.R, "f8.8", "°C")
    FLOW_TEMPERATURE_CH2 = IdSpec(31, "Flow temperature CH2", Access.R, "f8.8", "°C")
    DHW2_TEMPERATURE = IdSpec(32, "DHW2 temperature", Access.R, "f8.8", "°C")
    EXHAUST_TEMPERATURE = IdSpec(33, "Exhaust temperature", Access.R, "f8.8", "°C")
    BOILER_HEAT_EXCHANGER_TEMPERATURE = IdSpec(34, "Boiler heat exchanger temperature", Access.R, "f8.8", "°C")
    BOILER_FAN_SPEED = IdSpec(35, "Boiler fan speed (setpoint/actual)", Access.R)
    FLAME_CURRENT = IdSpec(36, "Flame current", Access.R, "f8.8", "µA")
    ROOM_TEMPERATURE_CH2 = IdSpec(37, "Room temperature CH2", Access.W, "f8.8", "°C")
    RELATIVE_HUMIDITY = IdSpec(38, "Relative humidity", Access.RW, "f8.8", "%")
    REMOTE_OVERRIDE_ROOM_SETPOINT_2 = IdSpec(39, "Remote override room setpoint 2", Access.R, "f8.8", "°C")
    DHW_SETPOINT_BOUNDS = IdSpec(48, "DHW setpoint upper/lower bound", Access.R)
    MAX_CH_SETPOINT_BOUNDS = IdSpec(49, "Max CH setpoint upper/lower bound", Access.R)
    DHW_SETPOINT = IdSpec(56, "DHW setpoint", Access.RW, "f8.8", "°C")
    MAX_CH_WATER_SETPOINT = IdSpec(57, "Max CH water setpoint", Access.RW, "f8.8", "°C")
    VENTILATION_STATUS = IdSpec(70, "Master status ventilation/heat-recovery", Access.R)
    REL_VENTILATION_POSITION = IdSpec(71, "Relative ventilation position (Vset)", Access.W)
    VENTILATION_ASF_FLAGS_OEM_FAULT_CODE = IdSpec(72, "ASF flags / OEM fault code (ventilation)", Access.R)
    VENTILATION_OEM_DIAGNOSTIC_CODE = IdSpec(73, "OEM diagnostic code ventilation/heat-recovery", Access.R)
    VENTILATION_CONFIGURATION = IdSpec(74, "Configuration ventilation/heat-recovery", Access.R)
    VENTILATION_OT_VERSION = IdSpec(75, "OpenTherm version ventilation/heat-recovery", Access.R)
    VENTILATION_PROD_VERSION = IdSpec(76, "Ventilation product version & type", Access.R)
    REL_VENTILATION = IdSpec(77, "Relative ventilation", Access.R)
    REL_HUMIDITY_EXHAUST = IdSpec(78, "Relative humidity (exhaust)", Access.R)
    CO2_LEVEL = IdSpec(79, "CO2 level", Access.R)
    SUPPLY_INLET_TEMPERATURE = IdSpec(80, "Supply inlet temperature", Access.R, "f8.8", "°C")
    SUPPLY_OUTLET_TEMPERATURE = IdSpec(81, "Supply outlet temperature", Access.R, "f8.8", "°C")
    EXHAUST_INLET_TEMPERATURE = IdSpec(82, "Exhaust inlet temperature", Access.R, "f8.8", "°C")
    EXHAUST_OUTLET_TEMPERATURE = IdSpec(83, "Exhaust outlet temperature", Access.R, "f8.8", "°C")
    ACTUAL_EXHAUST_FAN_SPEED = IdSpec(84, "Actual exhaust fan speed", Access.R)
    ACTUAL_INLET_FAN_SPEED = IdSpec(85, "Actual inlet fan speed", Access.R)
    VENTILATION_REMOTE_PARAM_FLAGS = IdSpec(86, "Remote-parameter flags ventilation/heat-recovery", Access.R)
    NOMINAL_VENTILATION_VALUE = IdSpec(87, "Nominal ventilation value", Access.RW)
    VENTILATION_NUM_TSPS = IdSpec(88, "Number of TSPs ventilation/heat-recovery", Access.R)
    VENTILATION_TSP_ENTRY = IdSpec(89, "TSP index/value ventilation/heat-recovery", Access.RW)
    VENTILATION_FAULT_BUFFER_SIZE = IdSpec(90, "Size of fault buffer ventilation/heat-recovery", Access.R)
    VENTILATION_FHB_ENTRY = IdSpec(91, "FHB entry index/value ventilation/heat-recovery", Access.R)
    BRAND_INDEX = IdSpec(93, "Brand index", Access.R)
    BRAND_VERSION_INDEX = IdSpec(94, "Brand version index", Access.R)
    BRAND_SERIAL_NUMBER_INDEX = IdSpec(95, "Brand serial number index", Access.R)
    COOLING_OPERATION_HOURS = IdSpec(96, "Cooling operation hours", Access.RW)
    POWER_CYCLES = IdSpec(97, "Power cycles", Access.RW)
    TYPE_OF_SENSOR = IdSpec(98, "Type of sensor", Access.W)
    REMOTE_OVERRIDE_OPERATING_MODE_HEATING = IdSpec(99, "Remote override operating mode heating", Access.RW)
    REMOTE_OVERRIDE_ROOM_SETPOINT_FUNCTION = IdSpec(100, "Remote override room setpoint function", Access.R)
    SOLAR_STORAGE_STATUS = IdSpec(101, "Solar storage status", Access.R)
    SOLAR_STORAGE_FAULT_FLAGS = IdSpec(102, "Solar storage fault flags", Access.R)
    SOLAR_STORAGE_CONFIGURATION = IdSpec(103, "Solar storage configuration", Access.R)
    SOLAR_STORAGE_PROD_VERSION = IdSpec(104, "Solar storage product version & type", Access.R)
    SOLAR_STORAGE_NUM_TSPS = IdSpec(105, "Number of TSPs solar storage", Access.R)
    SOLAR_STORAGE_TSP_ENTRY = IdSpec(106, "TSP index/value solar storage", Access.RW)
    SOLAR_STORAGE_FAULT_BUFFER_SIZE = IdSpec(107, "Size of fault buffer solar storage", Access.R)
    SOLAR_STORAGE_FHB_ENTRY = IdSpec(108, "FHB entry index/value solar storage", Access.R)
    ELECTRICITY_PRODUCER_STARTS = IdSpec(109, "Electricity producer starts", Access.RW)
    ELECTRICITY_PRODUCER_HOURS = IdSpec(110, "Electricity producer hours", Access.RW)
    ELECTRICITY_PRODUCTION = IdSpec(111, "Electricity production", Access.R)
    CUMULATIVE_ELECTRICITY_PRODUCTION = IdSpec(112, "Cumulative electricity production", Access.RW)
    UNSUCCESSFUL_BURNER_STARTS = IdSpec(113, "Number of un-successful burner starts", Access.RW)
    FLAME_SIGNAL_TOO_LOW_COUNT = IdSpec(114, "Number of times flame signal was too low", Access.RW)
    OEM_DIAGNOSTIC_CODE = IdSpec(115, "OEM diagnostic code", Access.R)
    SUCCESSFUL_BURNER_STARTS = IdSpec(116, "Successful burner starts", Access.RW)
    CH_PUMP_STARTS = IdSpec(117, "CH pump starts", Access.RW)
    DHW_PUMP_VALVE_STARTS = IdSpec(118, "DHW pump/valve starts", Access.RW)
    DHW_BURNER_STARTS = IdSpec(119, "DHW burner starts", Access.RW)
    BURNER_OPERATION_HOURS = IdSpec(120, "Burner operation hours", Access.RW)
    CH_PUMP_OPERATION_HOURS = IdSpec(121, "CH pump operation hours", Access.RW)
    DHW_PUMP_VALVE_OPERATION_HOURS = IdSpec(122, "DHW pump/valve operation hours", Access.RW)
    DHW_BURNER_OPERATION_HOURS = IdSpec(123, "DHW burner operation hours", Access.RW)
    MASTER_OT_VERSION = IdSpec(124, "OpenTherm version master", Access.W)
    SLAVE_OT_VERSION = IdSpec(125, "OpenTherm version slave", Access.R)
    MASTER_PROD_VERSION = IdSpec(126, "Master product version & type", Access.W)
    SLAVE_PROD_VERSION = IdSpec(127, "Slave product version & type", Access.W)

    def __init__(self, spec: IdSpec) -> None:
        self.id = spec.id
        self.spec = spec

    @classmethod
    def from_id(cls, msg_id: int) -> "Ids | None":
        return _ID_LOOKUP.get(msg_id)

    def __str__(self) -> str:
        return self.name

    def get_data_string(self, value: int):
        if self.spec.data_type == "f8.8":
            s = f"{decode_f8_8(value):.1f}"
        else:
            return f"{value:04X}"

        if self.spec.unit:
            s += f" {self.spec.unit}"
        return s

_ID_LOOKUP: dict[int, Ids] = {member.id: member for member in Ids}


def print_message(source: str, mt: MessageTypes, msg_id: Ids | int | None, data: int) -> None:
    if isinstance(msg_id, Ids):
        data_str = msg_id.get_data_string(data)
    else:
        data_str = f"{data:04X}"
    print(f"{source} {str(mt):16} ID: {msg_id}, data: {data_str}")


def send(
    sock: socket.socket,
    direction: str,
    mt: MessageTypes,
    msg_id: Ids | int,
    data: int,
) -> None:
    raw_id = msg_id if isinstance(msg_id, int) else msg_id.id
    payload = ((mt & 0x7) << 28) | ((raw_id & 0xFFF) << 16) | (data & 0xFFFF)
    ones = payload.bit_count()
    parity = ones & 1
    word = (parity << 31) | payload
    text = f"{direction}{word:08X}\n"
    sock.sendall(text.encode("utf-8"))
    print_message(direction, mt, msg_id, data)


def parse_line(raw_line: bytes) -> tuple[str, int, MessageTypes, int, Ids | int, int] | None:
    text = raw_line.decode("utf-8", errors="replace").rstrip("\r")
    if len(text) < 2:
        return None
    source = text[0]
    try:
        word = int(text[1:], 16)
    except ValueError:
        return None

    mt = MessageTypes((word >> 28) & 0x07)
    raw_id = (word >> 16) & 0xFF
    found = Ids.from_id(raw_id)
    msg_id: Ids | int = found if found is not None else raw_id
    data = word & 0xFFFF
    return source, word, mt, raw_id, msg_id, data

def decode_f8_8(raw_data: int) -> float:
    """Wandelt 16-Bit OpenTherm f8.8 (signed fixed-point) in float um."""
    val = raw_data & 0xFFFF
    if val & 0x8000:
        val -= 0x10000
    return val / 256.0


def encode_f8_8(value: float) -> int:
    """Wandelt einen float-Wert in 16-Bit OpenTherm f8.8 um."""
    scaled = round(value * 256.0)
    if not (-32768 <= scaled <= 32767):
        raise ValueError(f"Wert {value} außerhalb des f8.8-Bereichs (-128..127.996)")
    return scaled & 0xFFFF

@dataclass
class Message:
    msg_type: MessageTypes
    msg_id: Ids | int
    data: int = 0
    direction: str | None = None
    parity_ok: bool = True

    _registry: dict[int, type["Message"]] = None  # wird unten befüllt

    @property
    def raw_id(self) -> int:
        """Numerische OpenTherm-ID (0..255) für Bit-Operationen."""
        return self.msg_id.id if isinstance(self.msg_id, Ids) else int(self.msg_id)

    @classmethod
    def register(cls, msg_id: Ids | int):
        """Registriert eine Unterklasse für eine ID aus Ids (oder einen int)."""
        numeric_id = msg_id.id if isinstance(msg_id, Ids) else int(msg_id)

        def decorator(subcls: type["Message"]) -> type["Message"]:
            if Message._registry is None:
                Message._registry = {}
            Message._registry[numeric_id] = subcls
            return subcls

        return decorator

    @classmethod
    def from_word(cls, word: int, direction: str | None = None) -> "Message":
        parity_bit = (word >> 31) & 0x1
        parity_ok = ((word & 0x7FFFFFFF).bit_count() & 1) == parity_bit

        msg_type = MessageTypes((word >> 28) & 0x7)
        numeric_id = (word >> 16) & 0xFF
        data = word & 0xFFFF

        found = Ids.from_id(numeric_id)
        resolved_id: Ids | int = found if found is not None else numeric_id

        target_cls = (Message._registry or {}).get(numeric_id, cls)
        return target_cls._from_parts(
            msg_type=msg_type,
            msg_id=resolved_id,
            data=data,
            direction=direction,
            parity_ok=parity_ok,
        )

    def to_word(self, even_parity: bool = True) -> int:
        payload = (
            ((int(self.msg_type) & 0x7) << 28)
            | ((self.raw_id & 0xFF) << 16)
            | (self.data & 0xFFFF)
        )
        ones = payload.bit_count()
        parity = (ones & 1) if even_parity else ((ones & 1) ^ 1)
        return (parity << 31) | payload

    @classmethod
    def _from_parts(
        cls,
        *,
        msg_type: MessageTypes,
        msg_id: Ids | int,
        data: int,
        direction: str | None,
        parity_ok: bool,
    ) -> "Message":
        return cls(
            msg_type=msg_type,
            msg_id=msg_id,
            data=data,
            direction=direction,
            parity_ok=parity_ok,
        )

    def _reply_msg_type(self) -> MessageTypes:
        if self.msg_type == MessageTypes.READ_DATA:
            return MessageTypes.READ_ACK
        if self.msg_type == MessageTypes.WRITE_DATA:
            return MessageTypes.WRITE_ACK
        return self.msg_type

    def build_reply(self, data: int = 0) -> "Message":
        """Erzeugt eine Antwort-Nachricht mit passendem ACK-Typ und 16-Bit-Rohdaten."""
        return Message(
            msg_type=self._reply_msg_type(),
            msg_id=self.msg_id,
            data=data & 0xFFFF,
        )



@dataclass
class FloatMessage(Message):
    value: float = 0.0

    def __init__(
        self,
        msg_type: MessageTypes,
        msg_id: Ids | int,
        value: float = 0.0,
        *,
        data: int | None = None,
        direction: str | None = None,
        parity_ok: bool = True,
    ) -> None:
        raw_data = encode_f8_8(value) if data is None else data
        super().__init__(
            msg_type=msg_type,
            msg_id=msg_id,
            data=raw_data,
            direction=direction,
            parity_ok=parity_ok,
        )
        self.value = value

    @classmethod
    def _from_parts(
        cls,
        *,
        msg_type: MessageTypes,
        msg_id: Ids | int,
        data: int,
        direction: str | None,
        parity_ok: bool,
    ) -> "FloatMessage":
        return cls(
            msg_type=msg_type,
            msg_id=msg_id,
            value=decode_f8_8(data),
            data=data,
            direction=direction,
            parity_ok=parity_ok,
        )

    value: float = 0.0

    def build_reply(self, value: float = 0.0) -> "FloatMessage":
        """Erzeugt eine neue FloatMessage als Antwort (kodiert value als f8.8)."""
        return FloatMessage(
            msg_type=self._reply_msg_type(),
            msg_id=self.msg_id,
            value=value,
        )

@dataclass
class FloatTemperature(FloatMessage):
    temperature: float = 0.0

    def __init__(
        self,
        msg_type: MessageTypes,
        temperature: float,
        msg_id: Ids | int | None = None,
        *,
        data: int | None = None,
        direction: str | None = None,
        parity_ok: bool = True,
    ) -> None:
        target_id = msg_id if msg_id is not None else getattr(self, "msg_id", 0)
        raw_data = encode_f8_8(temperature) if data is None else data
        super().__init__(
            msg_type=msg_type,
            msg_id=target_id,
            data=raw_data,
            value=temperature,
            direction=direction,
            parity_ok=parity_ok,
        )
        self.temperature = temperature

    @classmethod
    def _from_parts(
        cls,
        *,
        msg_type: MessageTypes,
        msg_id: Ids | int,
        data: int,
        direction: str | None,
        parity_ok: bool,
    ) -> "FloatTemperature":
        kwargs: dict[str, object] = {
            "msg_type": msg_type,
            "temperature": decode_f8_8(data),
            "data": data,
            "direction": direction,
            "parity_ok": parity_ok,
        }
        if "msg_id" in inspect.signature(cls.__init__).parameters:
            kwargs["msg_id"] = msg_id
        return cls(**kwargs)  # type: ignore[arg-type]


@Message.register(Ids.BOILER_WATER_TEMPERATURE)
@dataclass
class FlowTemperature(FloatTemperature):
    msg_id: Ids = Ids.BOILER_WATER_TEMPERATURE

    def __init__(
        self,
        msg_type: MessageTypes,
        temperature: float,
        *,
        data: int | None = None,
        direction: str | None = None,
        parity_ok: bool = True,
    ) -> None:
        super().__init__(
            msg_type=msg_type,
            temperature=temperature,
            msg_id=Ids.BOILER_WATER_TEMPERATURE,
            data=data,
            direction=direction,
            parity_ok=parity_ok,
        )


@Message.register(Ids.ROOM_TEMPERATURE)
@dataclass
class RoomTemperature(FloatTemperature):
    msg_id: Ids = Ids.ROOM_TEMPERATURE

    def __init__(
        self,
        msg_type: MessageTypes,
        temperature: float,
        *,
        data: int | None = None,
        direction: str | None = None,
        parity_ok: bool = True,
    ) -> None:
        super().__init__(
            msg_type=msg_type,
            temperature=temperature,
            msg_id=Ids.ROOM_TEMPERATURE,
            data=data,
            direction=direction,
            parity_ok=parity_ok,
        )
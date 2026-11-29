from enum import IntEnum, Enum
from dataclasses import dataclass
from dataclasses import dataclass
import inspect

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
    ASF_FLAGS_OEM_FAULT_CODE = IdSpec(5, "ASF flags / OEM fault code", Access.R)
    REMOTE_PARAMETER_TRANSFER_ENABLE_FLAGS = IdSpec(6, "Remote-parameter transfer-enable flags", Access.R)
    REMOTE_OVERRIDE_ROOM_SETPOINT = IdSpec(9, "Remote override room setpoint", Access.R)
    NUMBER_OF_TRANSPARENT_SLAVE_PARAMETERS = IdSpec(10, "Number of transparent slave parameters", Access.R)
    SIZE_OF_FAULT_BUFFER = IdSpec(12, "Size of fault buffer", Access.R)
    MAX_REL_MOD_LEVEL = IdSpec(14, "Maximum relative modulation level setting", Access.W)
    MAX_BOILER_CAPACITY_MIN_MOD_LEVEL = IdSpec(15, "Max boiler capacity & min modulation level", Access.R)
    ROOM_SETPOINT = IdSpec(16, "Room setpoint", Access.W, "f8.8", "°C")
    REL_MOD_LEVEL = IdSpec(17, "Relative modulation level", Access.R)
    CH_WATER_PRESSURE = IdSpec(18, "CH water pressure", Access.R)
    DHW_FLOW_RATE = IdSpec(19, "DHW flow rate", Access.R)
    ROOM_TEMPERATURE = IdSpec(24, "Room temperature", Access.W, "f8.8", "°C")
    BOILER_WATER_TEMPERATURE = IdSpec(25, "Boiler water temperature", Access.R, "f8.8", "°C")
    DHW_TEMPERATURE = IdSpec(26, "DHW temperature", Access.R, "f8.8", "°C")
    OUTSIDE_TEMPERATURE = IdSpec(27, "Outside temperature", Access.R, "f8.8", "°C")
    RETURN_WATER_TEMPERATURE = IdSpec(28, "Return water temperature", Access.R, "f8.8", "°C")
    FLOW_TEMPERATURE_CH2 = IdSpec(31, "Flow temperature CH2", Access.R, "f8.8", "°C")
    DHW2_TEMPERATURE = IdSpec(32, "DHW2 temperature", Access.R, "f8.8", "°C")
    EXHAUST_TEMPERATURE = IdSpec(33, "Exhaust temperature", Access.R, "f8.8", "°C")
    DHW_SETPOINT = IdSpec(56, "DHW setpoint", Access.RW, "f8.8", "°C")
    REL_HUMIDITY_EXHAUST = IdSpec(78, "Relative humidity (exhaust)", Access.R)
    CO2_LEVEL = IdSpec(79, "CO2 level", Access.R)
    SUPPLY_INLET_TEMPERATURE = IdSpec(80, "Supply inlet temperature", Access.R, "f8.8", "°C")
    SUPPLY_OUTLET_TEMPERATURE = IdSpec(81, "Supply outlet temperature", Access.R, "f8.8", "°C")
    EXHAUST_INLET_TEMPERATURE = IdSpec(82, "Exhaust inlet temperature", Access.R, "f8.8", "°C")
    EXHAUST_OUTLET_TEMPERATURE = IdSpec(83, "Exhaust outlet temperature", Access.R, "f8.8", "°C")
    ACTUAL_EXHAUST_FAN_SPEED = IdSpec(84, "Actual exhaust fan speed", Access.R)
    ACTUAL_INLET_FAN_SPEED = IdSpec(85, "Actual inlet fan speed", Access.R)
    MASTER_OT_VERSION = IdSpec(124, "OpenTherm version master", Access.W)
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
        s: str = ""

        if self.spec.data_type == "f8.8":
            s = f"{(value >> 8) + (value & 0xFF) / 256:.1f}"
        else:
            return f"{value:04X}"
        
        if self.spec.unit:
            s += f" {self.spec.unit}"
        return s

_ID_LOOKUP: dict[int, Ids] = {member.id: member for member in Ids}


IDNAMES: dict[int, str] = {
    4: "Remote request",
    7: "Cooling control signal",
    8: "Control setpoint 2 (TsetCH2)",
    11: "TSP index/value",
    13: "FHB entry index/value",
    14: "Maximum relative modulation level setting",
    20: "Day of week & time of day",
    21: "Date",
    22: "Year",
    23: "Room setpoint CH2",
    29: "Solar storage temperature",
    30: "Solar collector temperature",
    34: "Boiler heat exchanger temperature",
    35: "Boiler fan speed (setpoint/actual)",
    36: "Flame current",
    37: "Room temperature CH2",
    38: "Relative humidity",
    39: "Remote override room setpoint 2",
    48: "DHW setpoint upper/lower bound",
    49: "Max CH setpoint upper/lower bound",
    57: "Max CH water setpoint",
    70: "Master status ventilation/heat-recovery",
    71: "Relative ventilation position (Vset)",
    72: "ASF flags / OEM fault code (ventilation)",
    73: "OEM diagnostic code ventilation/heat-recovery",
    74: "Configuration ventilation/heat-recovery",
    75: "OpenTherm version ventilation/heat-recovery",
    76: "Ventilation product version & type",
    77: "Relative ventilation",
    86: "Remote-parameter flags ventilation/heat-recovery",
    87: "Nominal ventilation value",
    88: "Number of TSPs ventilation/heat-recovery",
    89: "TSP index/value ventilation/heat-recovery",
    90: "Size of fault buffer ventilation/heat-recovery",
    91: "FHB entry index/value ventilation/heat-recovery",
    93: "Brand index",
    94: "Brand version index",
    95: "Brand serial number index",
    96: "Cooling operation hours",
    97: "Power cycles",
    98: "Type of sensor",
    99: "Remote override operating mode heating",
    100: "Remote override room setpoint function",
    101: "Solar storage status",
    102: "Solar storage fault flags",
    103: "Solar storage configuration",
    104: "Solar storage product version & type",
    105: "Number of TSPs solar storage",
    106: "TSP index/value solar storage",
    107: "Size of fault buffer solar storage",
    108: "FHB entry index/value solar storage",
    109: "Electricity producer starts",
    110: "Electricity producer hours",
    111: "Electricity production",
    112: "Cumulative electricity production",
    113: "Number of un-successful burner starts",
    114: "Number of times flame signal was too low",
    115: "OEM diagnostic code",
    116: "Successful burner starts",
    117: "CH pump starts",
    118: "DHW pump/valve starts",
    119: "DHW burner starts",
    120: "Burner operation hours",
    121: "CH pump operation hours",
    122: "DHW pump/valve operation hours",
    123: "DHW burner operation hours",
    125: "OpenTherm version slave",
}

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
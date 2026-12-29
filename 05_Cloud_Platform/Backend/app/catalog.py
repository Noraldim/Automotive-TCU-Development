"""Descriptions of fault codes and UDS answers."""

DTC = {
    "U0073-88": "CAN controller bus off",
    "U0100-87": "Lost communication with engine control module",
    "U0121-87": "Lost communication with ABS control module",
    "U0140-87": "Lost communication with body control module",
    "U0155-87": "Lost communication with instrument cluster",
    "U0401-81": "Invalid data from engine control module",
    "U0415-81": "Invalid data from ABS control module",
    "P0562-16": "System voltage below threshold",
    "P0563-17": "System voltage above threshold",
    "B1A01-87": "GNSS receiver sends no data",
    "B1A02-13": "GNSS position not available (antenna open)",
    "B1A10-87": "LTE modem does not respond",
    "B1A11-31": "SIM card not detected",
    "U1A12-87": "LTE network registration failed",
    "U1A13-87": "Cloud connection lost",
    "B1A20-51": "Firmware update failed",
    "B1A21-46": "Non-volatile memory corrupt",
    "B1A22-4B": "Electronics over temperature",
    "B1A23-47": "Watchdog reset",
}

NRC = {
    0x11: "service not supported", 0x12: "sub-function not supported", 0x13: "incorrect message length",
    0x22: "conditions not correct", 0x31: "request out of range", 0x33: "security access denied",
    0x35: "invalid key", 0x36: "too many attempts", 0x37: "time delay not expired",
    0x7E: "sub-function not supported in this session", 0x7F: "service not supported in this session",
}

DID = {0xF190: "VIN", 0xF18C: "Serial number", 0xF195: "Software version", 0xF191: "Hardware version", 0xF186: "Active session",
       0xD001: "Supply voltage", 0xD002: "GNSS", 0xD003: "Modem", 0xD004: "IMEI", 0xD005: "Vehicle", 0xD006: "Board temperature", 0xD007: "Boot count"}


def _value(did: int, v: bytes):
    """Physical value of the TCU's own identifiers, or None."""
    n = lambda a, b, s=False: int.from_bytes(v[a:b], "big", signed=s)
    sizes = {0xD001: 2, 0xD002: 10, 0xD003: 3, 0xD005: 4, 0xD006: 2, 0xD007: 2}
    if len(v) != sizes.get(did):
        return None
    if did == 0xD001:
        return f"{n(0, 2) / 1000:.2f} V"
    if did == 0xD002:
        return f"{'fix' if v[0] else 'no fix'}, {n(1, 5, True) / 1e7:.5f}, {n(5, 9, True) / 1e7:.5f}, {v[9]} satellites"
    if did == 0xD003:
        return f"link state {v[0]}, signal {v[1]}, fault {v[2]}"
    if did == 0xD005:
        return f"{n(0, 2) / 100:.1f} km/h, {n(2, 4)} rpm"
    if did == 0xD006:
        return f"{n(0, 2, True) / 10:.1f} \u00b0C"
    return str(n(0, 2))


def dtc_code(raw: bytes) -> str:
    """Three DTC bytes to the usual notation, for example C10087 to U0100-87."""
    return f"{'PCBU'[raw[0] >> 6]}{raw[0] >> 4 & 3}{raw[0] & 15:X}{raw[1]:02X}-{raw[2]:02X}"


def explain(resp_hex: str) -> str:
    """Readable form of a UDS response."""
    try:
        r = bytes.fromhex(resp_hex)
    except ValueError:
        return "malformed response"
    if not r:
        return "no response"
    if r[0] == 0x7F and len(r) >= 3:
        return f"Rejected: {NRC.get(r[2], f'code 0x{r[2]:02X}')}"
    if r[0] == 0x62 and len(r) >= 3:
        did, val = r[1] << 8 | r[2], r[3:]
        text = _value(did, val) or (val.decode("ascii") if val and all(32 <= c < 127 for c in val) else val.hex(" ").upper())
        return f"{DID.get(did, f'DID {did:04X}')}: {text}"
    if r[0] == 0x59 and len(r) >= 3 and r[1] in (0x02, 0x0A):
        codes = [dtc_code(r[i:i + 3]) for i in range(3, len(r) - 3, 4)]
        return "Fault codes: " + (", ".join(codes) or "none")
    if r[0] == 0x59 and len(r) >= 6 and r[1] == 0x01:
        return f"Number of fault codes: {r[4] << 8 | r[5]}"
    if r[0] == 0x54:
        return "Fault memory cleared"
    if r[0] == 0x7E:
        return "Tester present acknowledged"
    return r.hex(" ").upper()

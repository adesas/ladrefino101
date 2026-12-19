"""
Host-side verification tests for SMDPS CLU11 (0x4F1) bit-level spoofing
and WHL_SPD11 (0x386) checksum logic against sunnypilot/opendbc hyundai_can.dbc.
"""


def spoof_clu11(data: list[int]) -> tuple[bool, list[int]]:
    """Exact Python mirror of smdps_spoof_clu11() in include/smdps_protocol.h."""
    d = list(data)
    if len(d) < 3:
        return False, d
    is_mph = (d[2] & 0x02) != 0
    cutoff = 76 if is_mph else 120
    speed = d[1] | ((d[2] & 0x01) << 8)
    if speed < cutoff:
        d[1] = cutoff & 0xFF
        d[2] = (d[2] & 0xFE) | ((cutoff >> 8) & 0x01)
        return True, d
    return False, d


def decode_clu11(d: list[int]) -> dict:
    raw_vanz = d[1] | ((d[2] & 0x01) << 8)
    return {
        "CruiseSwState": d[0] & 0x07,
        "CruiseSwMain": (d[0] >> 3) & 0x01,
        "SldMainSW": (d[0] >> 4) & 0x01,
        "ParityBit1": (d[0] >> 5) & 0x01,
        "VanzDecimal": (d[0] >> 6) & 0x03,
        "Vanz_raw": raw_vanz,
        "Vanz_units": raw_vanz * 0.5,
        "SPEED_UNIT_MPH": (d[2] >> 1) & 0x01,
        "DetentOut": (d[2] >> 2) & 0x01,
        "RheostatLevel": (d[2] >> 3) & 0x1F,
        "CluInfo": d[3] & 0x01,
        "AmpInfo": (d[3] >> 1) & 0x01,
        "AliveCnt1": (d[3] >> 4) & 0x0F,
    }


def make_clu11(vanz_units: float, is_mph: bool, alive_cnt: int, cruise_sw: int = 0, rheostat: int = 12) -> list[int]:
    raw_vanz = int(round(vanz_units * 2.0))
    assert 0 <= raw_vanz <= 0x1FF
    b0 = (cruise_sw & 0x07) | (1 << 3) | (1 << 5) | (2 << 6)
    b1 = raw_vanz & 0xFF
    b2 = ((raw_vanz >> 8) & 0x01) | ((1 if is_mph else 0) << 1) | (1 << 2) | ((rheostat & 0x1F) << 3)
    b3 = 0x03 | ((alive_cnt & 0x0F) << 4)
    return [b0, b1, b2, b3]


def whl_spd11_checksum(d: list[int]) -> int:
    """Exact mirror of hkg_whl_spd11_checksum() and hyundaican.py."""
    bits = sum((b & (0x3F if (i & 1) else 0xFF)).bit_count() for i, b in enumerate(d))
    return (bits ^ 9) & 0x0F


def test_mph_below_cutoff_clamps_to_38_mph() -> None:
    for spd in (0.0, 5.0, 15.5, 31.5, 37.5):
        for alive in range(16):
            orig = make_clu11(spd, is_mph=True, alive_cnt=alive, cruise_sw=2, rheostat=21)
            clamped, out = spoof_clu11(orig)
            assert clamped is True
            dec_in = decode_clu11(orig)
            dec_out = decode_clu11(out)
            assert dec_out["Vanz_units"] == 38.0
            assert dec_out["SPEED_UNIT_MPH"] == 1
            for k in ("CruiseSwState", "CruiseSwMain", "SldMainSW", "ParityBit1",
                      "VanzDecimal", "DetentOut", "RheostatLevel", "CluInfo", "AmpInfo", "AliveCnt1"):
                assert dec_out[k] == dec_in[k], f"Field {k} corrupted!"


def test_mph_at_or_above_cutoff_unchanged() -> None:
    for spd in (38.0, 55.0, 75.5, 130.0):  # 130.0 -> raw 260 (tests 9th bit!)
        orig = make_clu11(spd, is_mph=True, alive_cnt=7)
        clamped, out = spoof_clu11(orig)
        assert clamped is False
        assert out == orig


def test_kph_below_cutoff_clamps_to_60_kph() -> None:
    for spd in (0.0, 10.0, 51.5, 59.5):
        orig = make_clu11(spd, is_mph=False, alive_cnt=11, cruise_sw=4, rheostat=9)
        clamped, out = spoof_clu11(orig)
        assert clamped is True
        dec_out = decode_clu11(out)
        assert dec_out["Vanz_units"] == 60.0
        assert dec_out["SPEED_UNIT_MPH"] == 0
        assert dec_out["AliveCnt1"] == 11
        assert dec_out["CruiseSwState"] == 4
        assert dec_out["RheostatLevel"] == 9


def test_kph_at_or_above_cutoff_unchanged() -> None:
    for spd in (60.0, 100.0, 140.5):  # 140.5 -> raw 281 (tests 9th bit!)
        orig = make_clu11(spd, is_mph=False, alive_cnt=3)
        clamped, out = spoof_clu11(orig)
        assert clamped is False
        assert out == orig


def test_panda_rdlr_bit_equivalence() -> None:
    """Verify byte-level smdps_spoof_clu11 matches sunnyhaibin/panda RDLR mask 0xFFFE00FF."""
    for is_mph in (False, True):
        for raw_spd in (0, 1, 64, 75, 76, 119, 120, 255, 256, 300):
            orig = make_clu11(raw_spd * 0.5, is_mph=is_mph, alive_cnt=raw_spd & 0xF)
            _, out = spoof_clu11(orig)

            # Reference sunnyhaibin/panda 32-bit little-endian RDLR logic
            rdlr = orig[0] | (orig[1] << 8) | (orig[2] << 16) | (orig[3] << 24)
            cutoff = 76 if ((orig[2] & 0x02) != 0) else 120
            veh_spd = orig[1] | ((orig[2] & 0x01) << 8)
            if veh_spd < cutoff:
                rdlr = (rdlr & 0xFFFE00FF) | (cutoff << 8)
            expected = [(rdlr >> (8 * i)) & 0xFF for i in range(4)]
            assert out == expected, f"Mismatch for mph={is_mph} raw={raw_spd}: {out} != {expected}"


def test_whl_spd11_checksum() -> None:
    zeros = [0] * 8
    assert whl_spd11_checksum(zeros) == 9
    sample = [0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0]
    expected = (sum((b & (0x3F if i % 2 else 0xFF)).bit_count() for i, b in enumerate(sample)) ^ 9) & 0x0F
    assert whl_spd11_checksum(sample) == expected


if __name__ == "__main__":
    test_mph_below_cutoff_clamps_to_38_mph()
    test_mph_at_or_above_cutoff_unchanged()
    test_kph_below_cutoff_clamps_to_60_kph()
    test_kph_at_or_above_cutoff_unchanged()
    test_panda_rdlr_bit_equivalence()
    test_whl_spd11_checksum()
    print("ALL SMDPS PROTOCOL TESTS PASSED!")

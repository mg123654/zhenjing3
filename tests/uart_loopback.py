"""USART1 board test for zhenjing3 with PARSER_CRC_ENABLE=0 (requires pyserial)."""
import argparse
import struct
import time

import serial


def frame(cmd, data=b""):
    return bytes((0x55, cmd, len(data))) + data + b"\xaa"


def check(port, name, request, expected):
    port.write(request)
    result = port.read(len(expected))
    if result != expected:
        raise RuntimeError(f"{name}: expected {len(expected)} bytes, got "
                           f"{len(result)}: {result[:80].hex(' ')}")


def run(port, points):
    port.reset_input_buffer()
    # A different reply rules out a passive TX/RX short.
    check(port, "unregistered", frame(0xff), frame(0xff, b"\x01"))
    check(port, "point length", frame(0xf0), frame(0xf0, b"\x02"))
    print("PASS command dispatch and invalid point length")
    for size in range(65):
        data = bytes((0x55, 0xaa, 0, 255)) * 16
        packet = frame(0, data[:size])
        check(port, f"echo {size}", packet, packet)
    print("PASS echo lengths 0..64, binary payload")
    packet = frame(0, b"split")
    port.write(packet[:4])
    time.sleep(0.02)
    check(port, "fragment", packet[4:], packet)
    for bad in (bytes.fromhex("12 34 55 00 41"), bytes.fromhex("55 00 00 ab")):
        check(port, "resync", bad + packet, packet)
    print("PASS fragmented frame, oversized length and bad tail recovery")
    for batch in range(32):
        packets = b"".join(frame(0, struct.pack("<HH", batch, i)) for i in range(32))
        check(port, f"batch {batch}", packets, packets)
    print("PASS 1024 ordered echoes in 32 bursts")
    if points:
        # Current firmware only queues points. Run on an isolated test bench.
        for i in range(points):
            expected = frame(0xf0, b"" if i < 1024 else b"\x03")
            check(port, f"point {i}", frame(0xf0, struct.pack("<HHH", 1+i, 2, 3)), expected)
        print(f"PASS {points} point requests (assumes empty queue at start)")
    check(port, "last echo", packet, packet)
    port.timeout = 0.1
    if port.read(1):
        raise RuntimeError("unexpected trailing data")
    print("PASS final echo, no extra data")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--points", type=int, choices=(0, 1, 1025), default=0,
                        help="optional point queue test, requires empty queue and isolated outputs")
    args = parser.parse_args()
    with serial.Serial(args.port, 115200, timeout=1, write_timeout=1) as uart:
        run(uart, args.points)

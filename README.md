# Trailer Test Bench

An Ubuntu C++ desktop application for exchanging classic J1939 CAN frames with an IPv4 UDP gateway.

## Build and run

```sh
sudo apt install build-essential cmake pkg-config libgtkmm-3.0-dev
cmake -S . -B build
cmake --build build
./build/TrailerTestBench
```

## Gateway connection

Set the gateway IPv4 address and destination port in settings/settings.json. Set `localPort` to the UDP listening port (1–65535, default 20001). Stop and restart listening to reload settings. Send VCU command sends one 36-byte binary PEAK packet.

- **vcuCanId** sets the extended 29-bit transmit ID (default 0x0CFF08EF).
- **receivePgns** lists accepted J1939 PGNs for binary PEAK and ASCII ID#DATA input. Only matching frames are decoded and logged. An empty list blocks all input. Omit the field to disable filtering.
- Use quoted hexadecimal values such as "0xFF00" or unquoted decimal integers such as 65280. Priority and source address do not affect filtering. For PDU1, use a zero destination byte (e.g. "0xEE00" for address claims). MCU and IMU messages can share a PGN.

## Receive logs

Each accepted CAN frame creates a separate file under `logs/<CAN ID>/` in the working directory. The filename uses UTC with microsecond precision and a unique suffix. Files contain the host receive timestamp, ID, PGN, CAN bytes and decoded fields where available. Unsupported IDs and invalid signal payloads retain their bytes. Filtered frames and outgoing commands create no files. Logs accumulate until removed, so monitor disk usage during long sessions.

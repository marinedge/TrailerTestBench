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

Enter the gateway's IPv4 address and UDP receive port. Set the local UDP port to the destination port configured on the gateway, then click **Start listening**. Outgoing datagrams use the same local port. The log shows both directions with timestamps and endpoints.

**J1939 ASCII frame** sends one frame per datagram as eight hexadecimal CAN ID digits, a `#`, and up to eight hexadecimal byte pairs, such as `18FEF100#00112233`. There is no newline or terminator. Matching incoming frames show the PGN, priority, source address, and destination address when applicable.

**Raw UDP bytes** sends the complete gateway datagram entered as hexadecimal bytes. Incoming data that does not match the ASCII format appears as hex. Gateway-specific automatic encoding requires the gateway's wire protocol. J1939 transport protocol segmentation and reassembly are outside the application's scope.

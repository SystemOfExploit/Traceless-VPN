# Traceless VPN

Self-hosted VPN client for your own server.

### [English](README.md) | [Русский](README_RU.md)

![Home](metadata/img-readme/home-screen.png)

Traceless installs a VPN on your server and manages the connection through the TP3 profile.

This project is based on [Amnezia VPN](https://github.com/amnezia-vpn/amnezia-client). Amnezia remains the upstream project. Traceless is distributed under the same [GNU GPL v3.0](LICENSE).

## TP3 and AmneziaWG

TP3 is a Traceless profile based on AmneziaWG 3.1 (`amneziawg-go` 3.1.20261116). It uses Curve25519 for key agreement and ChaCha20-Poly1305 for authenticated encryption, with a separate pre-shared key issued for every client. Traceless sets the profile parameters, issues keys, and manages the connection. [AmneziaWG 3.1 configuration](https://github.com/amnezia-vpn/amneziawg-go/blob/master/README.md#configuration) · [WireGuard cryptography](https://www.wireguard.com/protocol/)

| Capability | AmneziaWG 3.1 | TP3 in Traceless |
| --- | --- | --- |
| Packet headers | Configurable H1–H4 ranges and optional header protection | Uses the standard H1–H4 values with mandatory cryptographic header protection, as recommended by AmneziaWG 3.1. Header protection is required and validated. |
| Handshake camouflage | Supports I1–I5 special junk packets | Each connection builds a new client-only chain. One packet is a QUIC Initial long header of 1200–1232 bytes with a varying connection ID and packet-number length; the other packets and the junk train change count and size. The payload is not a real QUIC crypto frame. Random trailers further randomize handshake sizes. |
| Client keys | Supports a separate PSK for each peer | Traceless generates a separate PSK when it issues each client profile. |
| Packet sizes | Supports configurable padding | Content padding of 0–8 bytes keeps overhead low while randomizing sizes. The client calculates the tunnel MTU from the network interface MTU, whether the outer tunnel uses IPv4 or IPv6, and the TP3 overhead, reducing fragmentation. |
| Handshake timing | Configurable retry interval and attempt count | Retry interval of 2–3 seconds, MaxHandshakeAttempts 8–12 for faster failover. RekeyAfter 80–100 s and RejectAfter 120–150 s rotate encryption keys more frequently. Cookie-based flood protection stays enabled. |
| Fallback connection | The AmneziaWG tunnel uses UDP | Supported desktop builds of Traceless can fall back to a separate XRay REALITY connection over TCP. |

**TCP fallback** requires an XRay REALITY profile on the same server and both Kill Switch modes to be off. With fallback available, the client gives the initial TP3 handshake up to 8 seconds over UDP before it starts switching.

## What is new in 5.1.1.14

- **Per-session handshake camouflage.** TP3 no longer sends one fixed QUIC-shaped packet. The client builds a new I1–I5 chain and junk-train size on every connection. Existing servers do not need a reinstall; issued keys stay valid. A DPI that checks a real QUIC Initial will still see that the payload does not decrypt.

## What is new in 5.1.1.13

- **TP3 profile** replaces TP2 for new installations: QUIC-shaped handshake camouflage, random trailers, lower-overhead content padding, faster handshake and rekey timing, MTU calculation with padding overhead.
- **AmneziaWG updated to 3.1.20261116** on the server and on desktop clients, including upstream fixes for RandomTrailers handshake-cookie panic, cookie under-load behavior, and Jmin/Jmax validation.
- **Pinned server image**: the server container is pinned to `amneziavpn/amneziawg-go:3.1.20261116` instead of a floating tag.
- **Server network tuning**: enlarged UDP buffers and backlog sysctls are applied when the container starts.
- **Legacy cleanup before installation**: installing TP3 removes obsolete VPN containers from the server first (`amnezia-awg`, `amnezia-wireguard`, `amnezia-openvpn`, `amnezia-openvpn-cloak`, `amnezia-shadowsocks`, `amnezia-ipsec`, `amnezia-ssxray`). XRay REALITY is preserved because it provides the TCP fallback; non-VPN service containers are not touched.
- **TP1/TP2 migration path**: existing servers can be upgraded in place, preserving issued client keys.

### Upgrading an existing server from TP1/TP2

1. Open the server protocol settings in a profile with SSH access and select **Update protocol to TP3**.
2. Compare the SSH fingerprint with your server's host key and confirm the update.

The in-place upgrade applies to the running interface of a standard TP1/TP2 server. It preserves the address, port, wire parameters, and issued keys, so existing client profiles remain usable. If applying the update fails, Traceless restores the previous setting automatically. For the full TP3 camouflage profile (QUIC-shaped handshake, random trailers), reinstall the protocol on the server; reinstalling replaces the keys, so client profiles must be issued again.

## Build

Requirements: CMake, a C++ toolchain, Qt 6.10 or newer (Core, Gui, Network, Quick, Svg, and the Compat, RemoteObjects, HttpServer modules), Conan, and Qt Installer Framework for the Windows package.

```bat
deploy\build.bat -i ifw
```

```bash
deploy/build.sh
```

After checkout, load the submodules:

```bash
git submodule update --init --recursive
```

The Windows installer is produced in the build directory as `Traceless_<version>_windows_x64.exe`. The `deploy/build` directory is generated output and is not part of the source tree.

## Credits

- [Amnezia VPN](https://github.com/amnezia-vpn/amnezia-client) — the client this project is based on
- [AmneziaWG](https://docs.amnezia.org/documentation/amnezia-wg/), WireGuard, XRay, OpenVPN, OpenSSL, Qt

## License

[GNU General Public License v3.0](LICENSE).

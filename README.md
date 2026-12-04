# Traceless VPN

Self-hosted VPN client for your own server.

### [English](README.md) | [Русский](README_RU.md)

![Home](metadata/img-readme/home-screen.png)

Traceless installs a VPN on your server and manages the connection through the TP3.1 profile.

This project is based on [Amnezia VPN](https://github.com/amnezia-vpn/amnezia-client). Amnezia remains the upstream project. Traceless is distributed under the same [GNU GPL v3.0](LICENSE).

## TP3.1 and AmneziaWG

TP3.1 is a Traceless profile based on AmneziaWG 3.1 (`amneziawg-go` 3.1.20261116). It uses Curve25519 for key agreement and ChaCha20-Poly1305 for authenticated encryption, with a separate pre-shared key issued for every client. Traceless sets the profile parameters, issues keys, and manages the connection. [AmneziaWG 3.1 configuration](https://github.com/amnezia-vpn/amneziawg-go/blob/master/README.md#configuration) · [WireGuard cryptography](https://www.wireguard.com/protocol/)

| Capability | AmneziaWG 3.1 | TP3.1 in Traceless |
| --- | --- | --- |
| Packet headers | Configurable H1–H4 ranges and optional header protection | Uses the standard H1–H4 values with mandatory cryptographic header protection, as recommended by AmneziaWG 3.1. Header protection is required and validated. |
| Handshake obfuscation | Supports I1–I5 special junk packets | For each connection, Traceless builds a fresh prelude of 1–3 random UDP datagrams, each 32–192 bytes. With stock settings, this replaces the separate junk train. Random trailers still vary the actual AWG handshake size. |
| Client keys | Supports a separate PSK for each peer | Traceless generates a separate PSK when it issues each client profile. |
| Packet sizes | Supports configurable padding | Content padding of 0–8 bytes keeps overhead low while randomizing sizes. The client calculates the tunnel MTU from the network interface MTU, whether the outer tunnel uses IPv4 or IPv6, and the TP3.1 overhead, reducing fragmentation. |
| Handshake timing | Configurable retry interval and attempt count | The retry interval is 2–3 seconds, with a budget of 8–12 AWG handshake attempts. RekeyAfter 80–100 s and RejectAfter 120–150 s control key lifetime. Cookie-based flood protection stays enabled. |
| Fallback connection | The AmneziaWG tunnel uses UDP | On supported desktop builds, TP3.1 can switch to Xray VLESS with REALITY over TCP using XHTTP or RAW. |

**TCP fallback.** On the same Traceless server, configure **Xray → XHTTP → REALITY** alongside TP3.1 and make sure the client has a profile for both. XHTTP with REALITY uses HTTP/2 over TCP. An existing RAW/REALITY profile also works. With both Kill Switch modes off, the client tries TP3.1 over UDP first and begins switching after 5 seconds without a handshake.

## Updating an existing Windows installation

1. Disconnect the VPN and close Traceless. Run `Traceless_5.1.1.15_windows_x64.exe` and confirm replacement of the previous installation when prompted.
2. Reopen Traceless and check **About Traceless** for app version **5.1.1.15** and protocol **TP3.1**.
3. Connect using your existing TP3 profile. The updated client applies TP3.1 automatically and reuses the saved server address, port and keys. No SSH, server reinstall or profile reissue is required for an existing TP3 server.

## What is new in 5.1.1.13

- **TP3 profile** replaces TP2 for new installations: QUIC-shaped handshake camouflage, random trailers, lower-overhead content padding, faster handshake and rekey timing, MTU calculation with padding overhead.
- **AmneziaWG updated to 3.1.20261116** on the server, Linux and macOS builds that use the desktop service, including upstream fixes for RandomTrailers handshake-cookie panic, cookie under-load behavior, and Jmin/Jmax validation.
- **Pinned server image**: the server container is pinned to `amneziavpn/amneziawg-go:3.1.20261116` instead of a floating tag.
- **Server network tuning**: enlarged UDP buffers and backlog sysctls are applied when the container starts.
- **Legacy cleanup before installation**: installing TP3 removes obsolete VPN containers from the server first (`amnezia-awg`, `amnezia-wireguard`, `amnezia-openvpn`, `amnezia-openvpn-cloak`, `amnezia-shadowsocks`, `amnezia-ipsec`, `amnezia-ssxray`). XRay REALITY is preserved because it provides the TCP fallback; non-VPN service containers are not touched.
- **TP1/TP2 migration path**: existing servers can be upgraded in place, preserving issued client keys.

### Upgrading an existing server from TP1/TP2

1. Open the server protocol settings in a profile with SSH access and select **Update protocol to TP3.1**.
2. Compare the SSH fingerprint with your server's host key and confirm the update.

The in-place upgrade applies to the running interface of a standard TP1/TP2 server. It preserves the address, port, wire parameters, and issued keys, so existing client profiles remain usable. If applying the update fails, Traceless restores the previous setting automatically. For the full TP3 camouflage profile (including random trailers), reinstall the protocol on the server; reinstalling replaces the keys, so client profiles must be issued again.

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

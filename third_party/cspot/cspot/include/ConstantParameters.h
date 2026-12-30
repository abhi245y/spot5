#pragma once

#include <cstdint>

#define MAX_VOLUME 65536

// variable weakly set in ZeroconfAuthentificator.cpp
extern char deviceId[];

namespace cspot {
// Claimed client identity aligned across AP, clienttoken, login5, SPIRC,
// zeroconf, and PlayPlay (captured Linux desktop client 1.3.12.2781,
// app_version 131202781; keep in sync with PlayPlayKeyFetcher.cpp).
constexpr const char* const clientVersion = "1.3.12.2781";
constexpr uint64_t appVersionCode = 131202781ULL;
constexpr const char* const userAgent = "Spotify/131202781 Linux/Unknown";

// Static Linux x86_64 desktop fields for clienttoken NativeDesktopLinuxData
// (coherent Debian 6.12.5 amd64 uname tuple: release, version, and hardware
// agree on the same kernel). Static because uname() on PS5 leaks Orbis kernel
// strings inside desktop_linux.
constexpr const char* const linuxSystemName = "Linux";
constexpr const char* const linuxSystemRelease = "6.12.5-amd64";
constexpr const char* const linuxSystemVersion =
    "#1 SMP PREEMPT_DYNAMIC Debian 6.12.5-1 (2024-12-18)";
constexpr const char* const linuxHardware = "x86_64";

// AP handshake SystemInfo.system_information_string (nanopb buffer is 16 bytes,
// so keep <= 15 chars) and ClientResponseEncrypted.version_string (<= 31 chars).
constexpr const char* const informationString = "Spotify 1.3.12";
constexpr const char* const versionString = "Spotify 1.3.12.2781";

// Zeroconf + SPIRC identity. protocolVersion stays "2.7.1" for legacy Mercury
// SPIRC (go-librespot's "3.2.6" is for the newer dealer ConnectState protocol),
// while zeroconfProtocolVersion matches librespot / go-librespot's getInfo
// ("2.9.0") so modern Spotify mobile apps mint login5-compatible credentials.
// swVersion aligns with the claimed client version. brandName and deviceType
// drop "cspot" and SPEAKER in favor of the claimed desktop client; the
// user-visible device name still comes from settings.device_name (default "PS5").
constexpr const char* const brandName = "Spotify";
constexpr const char* const deviceType = "COMPUTER";
constexpr const char* const protocolVersion = "2.7.1";
constexpr const char* const zeroconfProtocolVersion = "2.9.0";
constexpr const char* const defaultDeviceName = "Spot5";
constexpr const char* const swVersion = "1.3.12.2781";

}  // namespace cspot
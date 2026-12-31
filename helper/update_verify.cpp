// spot5 - The signed manifest of a release (tools/sign-release.sh).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "update_verify.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string_view>

#include <mbedtls/ecdsa.h>
#include <mbedtls/sha256.h>
#include <mbedtls/sha512.h>

#include "service/update_release.hpp"

namespace update
{

namespace
{

constexpr std::string_view kNamespace = "spot5-release";
// Part of the key, not of this project: the keys were made for Dcord.
constexpr std::string_view kApplication = "ssh:ps5-discord-release";

bool hex(const std::string &text, std::array<unsigned char, 32> &out)
{
    if (text.size() != 64)
        return false;
    for (std::size_t i = 0; i < 64; ++i)
        if (!std::isxdigit(static_cast<unsigned char>(text[i])))
            return false;
    for (std::size_t i = 0; i < 32; ++i)
        out[i] = static_cast<unsigned char>(std::strtoul(text.substr(2 * i, 2).c_str(), nullptr, 16));
    return true;
}

// An SSH string: its length (big endian), then its bytes.
void put_string(std::string &out, std::string_view text)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<char>(text.size() >> shift));
    out += text;
}

const unsigned char *bytes(std::string_view text)
{
    return reinterpret_cast<const unsigned char *>(text.data());
}

} // namespace

bool parse_manifest(const std::string &text, Manifest &out)
{
    out = {};
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line != "spot5-update 1")
        return false;
    bool hashed = false;
    while (std::getline(lines, line))
    {
        const std::size_t space = line.find(' ');
        if (space == std::string::npos)
            continue;
        const std::string key = line.substr(0, space), value = line.substr(space + 1);
        if (key == "version")
            out.version = value;
        else if (key == "asset")
            out.asset = value;
        else if (key == "size")
            out.size = value.find_first_not_of("0123456789") == std::string::npos ? std::strtoull(value.c_str(), nullptr, 10) : 0;
        else if (key == "sha256")
            hashed = hex(value, out.sha256);
        else if (key == "min_from")
            out.min_from = value;
    }
    return version_ok(out.version) && version_ok(out.min_from) && out.asset == kZip && out.size > 0 && hashed;
}

bool signature_ok(const std::string &text, const std::string &signature, const unsigned char (*keys)[65],
                  std::size_t key_count)
{
    if (signature.size() != 69 || !(signature[0] & 0x01)) // the user-presence flag: the key was touched
        return false;
    // What ssh-keygen -Y sign signs (PROTOCOL.sshsig): a blob with the file's SHA-512.
    unsigned char hash[64];
    mbedtls_sha512(bytes(text), text.size(), hash, 0);
    std::string blob = "SSHSIG";
    put_string(blob, kNamespace);
    put_string(blob, "");
    put_string(blob, "sha512");
    put_string(blob, {reinterpret_cast<char *>(hash), sizeof hash});
    // A FIDO key signs SHA-256(application) || flags || counter || SHA-256(message) (PROTOCOL.u2f).
    unsigned char data[69], digest[32];
    mbedtls_sha256(bytes(kApplication), kApplication.size(), data, 0);
    std::memcpy(data + 32, signature.data(), 5);
    mbedtls_sha256(bytes(blob), blob.size(), data + 37, 0);
    mbedtls_sha256(data, sizeof data, digest, 0);

    bool ok = false;
    mbedtls_ecp_group group;
    mbedtls_ecp_point point;
    mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&group);
    mbedtls_ecp_point_init(&point);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);
    if (mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
        mbedtls_mpi_read_binary(&r, bytes(signature) + 5, 32) == 0 &&
        mbedtls_mpi_read_binary(&s, bytes(signature) + 37, 32) == 0)
        for (std::size_t i = 0; i < key_count && !ok; ++i)
            ok = mbedtls_ecp_point_read_binary(&group, &point, keys[i], 65) == 0 &&
                 mbedtls_ecp_check_pubkey(&group, &point) == 0 &&
                 mbedtls_ecdsa_verify(&group, digest, sizeof digest, &point, &r, &s) == 0;
    mbedtls_mpi_free(&s);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&point);
    mbedtls_ecp_group_free(&group);
    return ok;
}

} // namespace update

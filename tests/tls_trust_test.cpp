// spot5 - Which servers the console trusts: X509Bundle's check against chains made here.
// SPDX-License-Identifier: GPL-3.0-or-later
// "R4" is the root in our list. Some servers send it signed once more by "Old", which is not in it.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "BellLogger.h"
#include "X509Bundle.h"
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/x509_crt.h>

namespace
{

mbedtls_entropy_context entropy;
mbedtls_ctr_drbg_context rng;

struct Key
{
    mbedtls_pk_context pk;
    Key()
    {
        mbedtls_pk_init(&pk);
        assert(mbedtls_pk_setup(&pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) == 0);
        assert(mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(pk), mbedtls_ctr_drbg_random, &rng) == 0);
    }
};

using Der = std::vector<std::uint8_t>;

Der cert(const char *subject, Key &key, const char *issuer, Key &signer, bool ca, const char *until = "20400101000000")
{
    mbedtls_x509write_cert w;
    mbedtls_x509write_crt_init(&w);
    mbedtls_x509write_crt_set_version(&w, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&w, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&w, &key.pk);
    mbedtls_x509write_crt_set_issuer_key(&w, &signer.pk);
    unsigned char serial[] = {1};
    char host[] = "lyrics.test";
    mbedtls_x509_san_list name{};
    name.node.type = MBEDTLS_X509_SAN_DNS_NAME;
    name.node.san.unstructured_name.p = reinterpret_cast<unsigned char *>(host);
    name.node.san.unstructured_name.len = sizeof host - 1;
    assert(mbedtls_x509write_crt_set_serial_raw(&w, serial, 1) == 0);
    assert(mbedtls_x509write_crt_set_subject_name(&w, subject) == 0);
    assert(mbedtls_x509write_crt_set_issuer_name(&w, issuer) == 0);
    assert(mbedtls_x509write_crt_set_validity(&w, "20200101000000", until) == 0);
    assert(mbedtls_x509write_crt_set_basic_constraints(&w, ca, -1) == 0);
    if (!ca)
        assert(mbedtls_x509write_crt_set_subject_alternative_name(&w, &name) == 0);
    unsigned char buffer[2048];
    const int n = mbedtls_x509write_crt_der(&w, buffer, sizeof buffer, mbedtls_ctr_drbg_random, &rng);
    assert(n > 0);
    mbedtls_x509write_crt_free(&w);
    return {buffer + sizeof buffer - n, buffer + sizeof buffer};
}

// As a TLS connection asks it, see X509Bundle::attach.
bool trusted(const std::vector<Der> &sent, const char *host = "lyrics.test")
{
    mbedtls_x509_crt chain, dummy;
    mbedtls_x509_crt_init(&chain);
    mbedtls_x509_crt_init(&dummy);
    for (const Der &der : sent)
        assert(mbedtls_x509_crt_parse_der(&chain, der.data(), der.size()) == 0);
    std::uint32_t flags = 0;
    const int rc = mbedtls_x509_crt_verify(&chain, &dummy, nullptr, host, &flags, bell::X509Bundle::crtVerifyCallback, nullptr);
    mbedtls_x509_crt_free(&chain);
    return rc == 0 && flags == 0;
}

void list_of(const Der &root) // the format of assets/x509_bundle.bin
{
    mbedtls_x509_crt crt;
    mbedtls_x509_crt_init(&crt);
    assert(mbedtls_x509_crt_parse_der(&crt, root.data(), root.size()) == 0);
    Der list{0, 1};
    for (const std::size_t n : {crt.subject_raw.len, crt.pk_raw.len})
    {
        list.push_back(static_cast<std::uint8_t>(n >> 8));
        list.push_back(static_cast<std::uint8_t>(n));
    }
    list.insert(list.end(), crt.subject_raw.p, crt.subject_raw.p + crt.subject_raw.len);
    list.insert(list.end(), crt.pk_raw.p, crt.pk_raw.p + crt.pk_raw.len);
    bell::X509Bundle::init(list.data(), list.size());
    mbedtls_x509_crt_free(&crt);
}

} // namespace

int main()
{
    bell::setDefaultLogger();
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&rng);
    assert(mbedtls_ctr_drbg_seed(&rng, mbedtls_entropy_func, &entropy, nullptr, 0) == 0);

    Key r4, old, middle, server, thief;
    list_of(cert("CN=R4", r4, "CN=R4", r4, true));
    const Der leaf = cert("CN=server", server, "CN=Middle", middle, false);
    const Der mid = cert("CN=Middle", middle, "CN=R4", r4, true);
    const Der cross = cert("CN=R4", r4, "CN=Old", old, true);

    assert(trusted({leaf, mid}));        // the root not sent
    assert(trusted({leaf, mid, cross})); // lrclib.net and clashgram.org
    assert(!trusted({leaf, mid, cross}, "other.test"));
    assert(!trusted({cert("CN=server", server, "CN=Middle", middle, false, "20210101000000"), mid, cross})); // expired
    assert(!trusted({leaf, mid, cert("CN=R4", r4, "CN=Old", old, true, "20210101000000")}));

    // The root's name with another key, alone and with the real one behind it.
    const Der false_root = cert("CN=R4", thief, "CN=Old", old, true);
    const Der false_mid = cert("CN=Middle", middle, "CN=R4", thief, true);
    assert(!trusted({leaf, false_mid, false_root}));
    assert(!trusted({leaf, false_mid, cross}));
    assert(!trusted({leaf, false_mid, false_root, cross}));

    // A server's own certificate with the root's name and key, which anybody can copy.
    assert(!trusted({cert("CN=R4", r4, "CN=Old", thief, false)}));
    assert(!trusted({cert("CN=server", server, "CN=server", server, false)})); // signed by itself
    // In between stands one that may not sign others.
    assert(!trusted({leaf, cert("CN=Middle", middle, "CN=R4", r4, false), cross}));
    std::puts("tls_trust_test: ok");
}

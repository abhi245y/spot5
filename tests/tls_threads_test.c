// spot5 - Host check: the TLS library with our settings, used by several threads at once as the
// app does (covers, music, Home). Without MBEDTLS_THREADING_C it fails or crashes at once.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include <psa/crypto.h>

enum { kThreads = 8, kRounds = 3000 };

// The steps of a TLS 1.3 handshake that share state: a key pair, a secret, their end.
static void *handshakes(void *failures)
{
    for (int i = 0; i < kRounds; ++i)
    {
        psa_key_attributes_t pair = PSA_KEY_ATTRIBUTES_INIT, secret = PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_usage_flags(&pair, PSA_KEY_USAGE_DERIVE);
        psa_set_key_algorithm(&pair, PSA_ALG_ECDH);
        psa_set_key_type(&pair, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_MONTGOMERY));
        psa_set_key_bits(&pair, 255);
        psa_set_key_usage_flags(&secret, PSA_KEY_USAGE_SIGN_MESSAGE);
        psa_set_key_algorithm(&secret, PSA_ALG_HMAC(PSA_ALG_SHA_256));
        psa_set_key_type(&secret, PSA_KEY_TYPE_HMAC);

        psa_key_id_t a = 0, b = 0;
        unsigned char bytes[32], mac[32];
        size_t size = 0;
        memset(bytes, i, sizeof(bytes));
        int bad = psa_generate_key(&pair, &a) != PSA_SUCCESS;
        bad |= psa_import_key(&secret, bytes, sizeof(bytes), &b) != PSA_SUCCESS;
        bad |= psa_mac_compute(b, PSA_ALG_HMAC(PSA_ALG_SHA_256), bytes, sizeof(bytes), mac, sizeof(mac), &size) !=
               PSA_SUCCESS;
        bad |= psa_destroy_key(a) != PSA_SUCCESS;
        bad |= psa_destroy_key(b) != PSA_SUCCESS;
        *(int *)failures += bad;
    }
    return NULL;
}

int main(void)
{
    pthread_t threads[kThreads];
    int failures[kThreads] = {0}, all = 0;
    if (psa_crypto_init() != PSA_SUCCESS)
        return 2;
    for (int i = 0; i < kThreads; ++i)
        if (pthread_create(&threads[i], NULL, handshakes, &failures[i]) != 0)
            return 2;
    for (int i = 0; i < kThreads; ++i)
    {
        if (pthread_join(threads[i], NULL) != 0)
            return 2;
        all += failures[i];
    }
    printf("tls_threads_test: %s (%d of %d rounds failed)\n", all ? "FAILED" : "ok", all, kThreads * kRounds);
    return all != 0;
}

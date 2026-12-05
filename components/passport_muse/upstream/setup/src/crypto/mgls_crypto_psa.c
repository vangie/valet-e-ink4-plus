/* PSA Crypto backend for the setup core: uses the firmware's own mbedTLS/PSA instead of
 * the built-in SHA-256 / AES / GCM and micro-ecc. Same interface as mgls_crypto_builtin.c. */
#include <string.h>
#include <psa/crypto.h>
#include "mgls_crypto.h"

void mglsc_wipe(void *buf, size_t len)
{
    volatile uint8_t *p = buf;
    while (len--) { *p++ = 0; }
}

bool mglsc_ct_equal(const uint8_t *a, const uint8_t *b, size_t len)
{
    volatile uint8_t d = 0;
    for (size_t i = 0; i < len; i++) { d |= a[i] ^ b[i]; }
    return d == 0;
}

int mglsc_init(int (*rng)(void *ctx, uint8_t *out, size_t len), void *ctx)
{
    (void)rng;
    (void)ctx;
    return psa_crypto_init() == PSA_SUCCESS ? 0 : -1;
}

int mglsc_sha256(const uint8_t *data, size_t len, uint8_t out[MGLSC_HASH_LEN])
{
    size_t n = 0;
    return psa_hash_compute(PSA_ALG_SHA_256, data, len, out, MGLSC_HASH_LEN, &n) == PSA_SUCCESS && n == MGLSC_HASH_LEN ? 0 : -1;
}

int mglsc_sha256_init(mglsc_sha256_ctx_t *ctx)
{
    ctx->op = (psa_hash_operation_t)PSA_HASH_OPERATION_INIT;
    return psa_hash_setup(&ctx->op, PSA_ALG_SHA_256) == PSA_SUCCESS ? 0 : -1;
}

int mglsc_sha256_update(mglsc_sha256_ctx_t *ctx, const uint8_t *data, size_t len)
{
    return psa_hash_update(&ctx->op, data, len) == PSA_SUCCESS ? 0 : -1;
}

int mglsc_sha256_final(mglsc_sha256_ctx_t *ctx, uint8_t out[MGLSC_HASH_LEN])
{
    size_t n = 0;
    psa_status_t st = psa_hash_finish(&ctx->op, out, MGLSC_HASH_LEN, &n);
    if (st != PSA_SUCCESS || n != MGLSC_HASH_LEN) {
        psa_hash_abort(&ctx->op);
        return -1;
    }
    return 0;
}

int mglsc_hmac_sha256(const uint8_t *key, size_t key_len, const uint8_t *const parts[],
                      const size_t lens[], int n, uint8_t out[MGLSC_HASH_LEN])
{
    static const uint8_t zero = 0;
    const psa_algorithm_t alg = PSA_ALG_HMAC(PSA_ALG_SHA_256);
    psa_key_attributes_t at = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t id = 0;
    psa_mac_operation_t op = PSA_MAC_OPERATION_INIT;
    size_t olen = 0;
    int err = -1;

    /* PSA refuses an empty key; HMAC pads the key with zeros, so one zero byte is the same key. */
    if (key_len == 0) { key = &zero; key_len = 1; }
    psa_set_key_type(&at, PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&at, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&at, alg);
    if (psa_import_key(&at, key, key_len, &id) != PSA_SUCCESS) { return -1; }
    if (psa_mac_sign_setup(&op, id, alg) == PSA_SUCCESS) {
        int ok = 1;
        for (int i = 0; ok && i < n; i++) {
            if (lens[i]) { ok = psa_mac_update(&op, parts[i], lens[i]) == PSA_SUCCESS; }
        }
        if (ok && psa_mac_sign_finish(&op, out, MGLSC_HASH_LEN, &olen) == PSA_SUCCESS && olen == MGLSC_HASH_LEN) {
            err = 0;
        }
    }
    psa_mac_abort(&op);
    psa_destroy_key(id);
    return err;
}

int mglsc_hkdf_expand32(const uint8_t prk[MGLSC_HASH_LEN], const uint8_t *info, size_t info_len,
                        uint8_t out[MGLSC_HASH_LEN])
{
    static const uint8_t one = 1;
    const uint8_t *parts[2] = {info, &one};
    size_t lens[2] = {info_len, 1};
    return mglsc_hmac_sha256(prk, MGLSC_HASH_LEN, parts, lens, 2, out);
}

int mglsc_hkdf32(const uint8_t *salt, size_t salt_len, const uint8_t *ikm, size_t ikm_len,
                 const uint8_t *info, size_t info_len, uint8_t out[MGLSC_HASH_LEN])
{
    uint8_t prk[MGLSC_HASH_LEN];
    const uint8_t *parts[1] = {ikm};
    size_t lens[1] = {ikm_len};
    int err = mglsc_hmac_sha256(salt, salt_len, parts, lens, 1, prk);
    if (!err) { err = mglsc_hkdf_expand32(prk, info, info_len, out); }
    mglsc_wipe(prk, sizeof(prk));
    return err;
}

static int gcm_run(int seal, const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad,
                   size_t aad_len, uint8_t *buf, size_t len)
{
    psa_key_attributes_t at = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t id = 0;
    size_t olen = 0;
    psa_status_t st;

    psa_set_key_type(&at, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&at, 256);
    psa_set_key_usage_flags(&at, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&at, PSA_ALG_GCM);
    if (psa_import_key(&at, key, 32, &id) != PSA_SUCCESS) { return -1; }
    /* In place: the sealed output (ciphertext then 16-byte tag) starts where the input does. */
    if (seal) {
        st = psa_aead_encrypt(id, PSA_ALG_GCM, nonce, 12, aad, aad_len, buf, len, buf, len + 16, &olen);
    } else {
        st = psa_aead_decrypt(id, PSA_ALG_GCM, nonce, 12, aad, aad_len, buf, len + 16, buf, len, &olen);
    }
    psa_destroy_key(id);
    return st == PSA_SUCCESS ? 0 : -1;
}

int mglsc_gcm_seal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad,
                   size_t aad_len, uint8_t *buf, size_t len)
{
    return gcm_run(1, key, nonce, aad, aad_len, buf, len);
}

int mglsc_gcm_open(const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad,
                   size_t aad_len, uint8_t *buf, size_t len)
{
    return gcm_run(0, key, nonce, aad, aad_len, buf, len);
}

static void p256_attr(psa_key_attributes_t *at)
{
    psa_set_key_type(at, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(at, 256);
    psa_set_key_usage_flags(at, PSA_KEY_USAGE_DERIVE);
    psa_set_key_algorithm(at, PSA_ALG_ECDH);
}

static int p256_finish(mglsc_p256_t *key, uint8_t pub[65])
{
    size_t n = 0;
    if (psa_export_public_key(key->id, pub, 65, &n) != PSA_SUCCESS || n != 65) {
        psa_destroy_key(key->id);
        key->id = 0;
        return -1;
    }
    return 0;
}

int mglsc_p256_keygen(mglsc_p256_t *key, uint8_t pub[65])
{
    psa_key_attributes_t at = PSA_KEY_ATTRIBUTES_INIT;
    key->id = 0;
    p256_attr(&at);
    if (psa_generate_key(&at, &key->id) != PSA_SUCCESS) { key->id = 0; return -1; }
    return p256_finish(key, pub);
}

int mglsc_p256_import(mglsc_p256_t *key, const uint8_t priv[32], uint8_t pub[65])
{
    psa_key_attributes_t at = PSA_KEY_ATTRIBUTES_INIT;
    key->id = 0;
    p256_attr(&at);
    if (psa_import_key(&at, priv, 32, &key->id) != PSA_SUCCESS) { key->id = 0; return -1; }
    return p256_finish(key, pub);
}

int mglsc_p256_ecdh(mglsc_p256_t *key, const uint8_t peer[65], uint8_t ss[32])
{
    size_t n = 0;
    if (peer[0] != 0x04 || psa_raw_key_agreement(PSA_ALG_ECDH, key->id, peer, 65, ss, 32, &n) != PSA_SUCCESS || n != 32) {
        mglsc_wipe(ss, 32);
        return -1;
    }
    return 0;
}

void mglsc_p256_free(mglsc_p256_t *key)
{
    if (key->id) { psa_destroy_key(key->id); }
    key->id = 0;
}

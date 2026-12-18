#define SUMMA_CRYPTO_IMPLEMENTATION
#include <summa/crypto/crypto.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void print_hex(const char* label, const uint8_t* bytes, size_t len) {
    char buf[129];
    if (len * 2u >= sizeof(buf)) {
        return;
    }
    size_t n = summa_crypto_hex_encode(bytes, len, buf, sizeof(buf), false);
    buf[n]   = '\0';
    printf("%s: %s\n", label, buf);
}

int main(void) {
    /* Static demonstration keys (not for production without OS CSPRNG). */
    uint8_t alice_priv[SUMMA_CRYPTO_X25519_KEY_SIZE] = {
        0x77, 0x07, 0x6d, 0x0a, 0x73, 0x18, 0xa5, 0x7d, 0x3c, 0x16, 0xc1, 0x72, 0x51, 0xb2, 0x66, 0x45,
        0xdf, 0x4c, 0x2f, 0x87, 0xeb, 0xc0, 0x99, 0x2a, 0xb1, 0x77, 0xfb, 0xa5, 0x1d, 0xb9, 0x2c, 0x2a,
    };
    uint8_t bob_priv[SUMMA_CRYPTO_X25519_KEY_SIZE] = {
        0x5d, 0xab, 0x08, 0x7e, 0x62, 0x4a, 0x8a, 0x4b, 0x79, 0xe1, 0x7f, 0x8b, 0x83, 0x80, 0x0e, 0xe6,
        0x6f, 0x3b, 0xb1, 0x29, 0x26, 0x18, 0xb6, 0xfd, 0x1c, 0x2f, 0x8b, 0x27, 0xff, 0x88, 0xe0, 0xeb,
    };

    uint8_t alice_pub[SUMMA_CRYPTO_X25519_KEY_SIZE];
    uint8_t bob_pub[SUMMA_CRYPTO_X25519_KEY_SIZE];
    summa_x25519_public_key(alice_pub, alice_priv);
    summa_x25519_public_key(bob_pub, bob_priv);

    uint8_t alice_shared[SUMMA_CRYPTO_X25519_KEY_SIZE];
    uint8_t bob_shared[SUMMA_CRYPTO_X25519_KEY_SIZE];
    if (!summa_x25519(alice_shared, alice_priv, bob_pub) || !summa_x25519(bob_shared, bob_priv, alice_pub) ||
        !summa_crypto_ct_eq(alice_shared, bob_shared, sizeof(alice_shared))) {
        fprintf(stderr, "X25519 key agreement failed\n");
        return 1;
    }
    print_hex("X25519 shared", alice_shared, sizeof(alice_shared));

    /* Derive AEAD session key via HKDF-SHA256 */
    const char* info = "summa/crypto/example-v1";
    uint8_t     session_key[SUMMA_CRYPTO_CHACHA20_KEY_SIZE];
    if (!summa_hkdf_sha256(
            nullptr, 0u, alice_shared, sizeof(alice_shared), info, strlen(info), session_key, sizeof(session_key))) {
        fprintf(stderr, "HKDF failed\n");
        return 1;
    }

    const uint8_t nonce[SUMMA_CRYPTO_CHACHA20_NONCE_SIZE] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const char*   aad                                     = "header-v1";
    const char*   msg                                     = "Hello from summa/crypto!";
    size_t        msg_len                                 = strlen(msg);

    uint8_t ct[64];
    uint8_t tag[SUMMA_CRYPTO_POLY1305_TAG_SIZE];
    if (!summa_chacha20_poly1305_encrypt(session_key, nonce, aad, strlen(aad), msg, msg_len, ct, tag)) {
        fprintf(stderr, "AEAD encrypt failed\n");
        return 1;
    }

    char   ct_b64[128];
    size_t b64_len  = summa_crypto_base64url_encode(ct, msg_len, ct_b64, sizeof(ct_b64), false);
    ct_b64[b64_len] = '\0';
    printf("Ciphertext (base64url): %s\n", ct_b64);
    print_hex("AEAD tag", tag, sizeof(tag));

    uint8_t decrypted[64];
    if (!summa_chacha20_poly1305_decrypt(session_key, nonce, aad, strlen(aad), ct, msg_len, tag, decrypted)) {
        fprintf(stderr, "AEAD decrypt failed\n");
        return 1;
    }
    decrypted[msg_len] = '\0';
    printf("Decrypted: %s\n", (const char*)decrypted);

    uint8_t digest[SUMMA_CRYPTO_SHA256_DIGEST_SIZE];
    summa_sha256(decrypted, msg_len, digest);
    print_hex("SHA-256", digest, sizeof(digest));

    /* Generate ephemeral Ed25519 keypair from OS CSPRNG, sign and verify */
    uint8_t ed_seed[SUMMA_CRYPTO_ED25519_SEED_SIZE];
    uint8_t ed_pub[SUMMA_CRYPTO_ED25519_PUBLIC_KEY_SIZE];
    uint8_t ed_sig[SUMMA_CRYPTO_ED25519_SIGNATURE_SIZE];
    if (!summa_crypto_random_bytes(ed_seed, sizeof(ed_seed))) {
        fprintf(stderr, "CSPRNG failed\n");
        return 1;
    }
    summa_ed25519_public_key(ed_pub, ed_seed);
    summa_ed25519_sign(ed_sig, decrypted, msg_len, ed_seed);
    if (!summa_ed25519_verify(ed_sig, decrypted, msg_len, ed_pub)) {
        fprintf(stderr, "Ed25519 verify failed\n");
        return 1;
    }
    print_hex("Ed25519 pub", ed_pub, sizeof(ed_pub));
    print_hex("Ed25519 sig", ed_sig, sizeof(ed_sig));

    summa_crypto_wipe(ed_seed, sizeof(ed_seed));
    summa_crypto_wipe(alice_priv, sizeof(alice_priv));
    summa_crypto_wipe(bob_priv, sizeof(bob_priv));
    summa_crypto_wipe(alice_shared, sizeof(alice_shared));
    summa_crypto_wipe(bob_shared, sizeof(bob_shared));
    summa_crypto_wipe(session_key, sizeof(session_key));
    return 0;
}

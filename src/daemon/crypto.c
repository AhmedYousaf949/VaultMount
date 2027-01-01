#include "crypto.h"
#include <errno.h>
#include <sodium.h>
#include <string.h>

#define NONCE crypto_aead_xchacha20poly1305_ietf_NPUBBYTES /* 24 */
#define TAG crypto_aead_xchacha20poly1305_ietf_ABYTES      /* 16 */

/* Key file layout: "VMK1" passes(4) memory(4) salt(16) reserved(4) nonce(24) wrapped(48) */
#define K_SALT 12
#define K_NONCE 32
#define K_WRAPPED 56

static void put32(unsigned char *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = v >> (8 * i);
}
static uint32_t get32(const unsigned char *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

int crypto_start(void) { return sodium_init() < 0 ? -1 : 0; }
Keys *keys_new(void) { return sodium_malloc(sizeof(Keys)); }
void keys_free(Keys *k) { sodium_free(k); } /* sodium_free zeroes the memory first */

static unsigned char *derive_kek(const unsigned char *kf, const char *pw) {
    unsigned char *kek = sodium_malloc(32);
    if (kek && crypto_pwhash(kek, 32, pw, strlen(pw), kf + K_SALT, get32(kf + 4),
                             get32(kf + 8), crypto_pwhash_ALG_ARGON2ID13)) {
        sodium_free(kek);
        kek = NULL;
    }
    return kek;
}

static int wrap(unsigned char *kf, const char *pw, const unsigned char *master,
                uint32_t passes, uint32_t memory) {
    memset(kf, 0, KEYFILE_LEN);
    memcpy(kf, "VMK1", 4);
    put32(kf + 4, passes);
    put32(kf + 8, memory);
    randombytes_buf(kf + K_SALT, 16);
    randombytes_buf(kf + K_NONCE, NONCE);
    unsigned char *kek = derive_kek(kf, pw);
    if (!kek) return -2;
    crypto_aead_xchacha20poly1305_ietf_encrypt(kf + K_WRAPPED, NULL, master, 32, kf, K_NONCE,
                                               NULL, kf + K_NONCE, kek);
    sodium_free(kek);
    return 0;
}

static int unwrap(const unsigned char *kf, const char *pw, unsigned char *master) {
    /* Limits stop a damaged file from asking for an absurd amount of memory. */
    if (memcmp(kf, "VMK1", 4) || get32(kf + 4) < 1 || get32(kf + 4) > 20 ||
        get32(kf + 8) < 8192 || get32(kf + 8) > 1024u * 1024 * 1024)
        return -1;
    unsigned char *kek = derive_kek(kf, pw);
    if (!kek) return -2;
    int bad = crypto_aead_xchacha20poly1305_ietf_decrypt(master, NULL, NULL, kf + K_WRAPPED,
                                                         32 + TAG, kf, K_NONCE, kf + K_NONCE, kek);
    sodium_free(kek);
    return bad ? -1 : 0;
}

int keyfile_create(unsigned char *out, const char *pw, uint32_t passes, uint32_t memory) {
    unsigned char *master = sodium_malloc(32);
    if (!master) return -2;
    randombytes_buf(master, 32);
    int r = wrap(out, pw, master, passes, memory);
    sodium_free(master);
    return r;
}

int keyfile_open(const unsigned char *in, const char *pw, Keys *k) {
    unsigned char *master = sodium_malloc(32);
    if (!master) return -2;
    int r = unwrap(in, pw, master);
    if (!r) {
        /* Separate keys, so contents and names never share one. */
        crypto_kdf_derive_from_key(k->content, 32, 1, "VMcontnt", master);
        crypto_kdf_derive_from_key(k->names, 32, 2, "VMnames_", master);
    }
    sodium_free(master);
    return r;
}

int keyfile_rewrap(const unsigned char *in, const char *old_pw, const char *new_pw,
                   unsigned char *out) {
    unsigned char *master = sodium_malloc(32);
    if (!master) return -2;
    int r = unwrap(in, old_pw, master);
    if (!r) r = wrap(out, new_pw, master, get32(in + 4), get32(in + 8));
    sodium_free(master);
    return r;
}

void header_make(unsigned char *h) {
    memset(h, 0, HEADER);
    memcpy(h, "VMF1", 4);
    h[4] = 1;
    randombytes_buf(h + 8, FILE_ID);
}
int header_check(const unsigned char *h) { return memcmp(h, "VMF1\1\0\0\0", 8) ? -1 : 0; }

/* The file ID and block number are authenticated with the data, so a block
 * copied to another file or position no longer opens. */
static void block_ad(unsigned char ad[32], const unsigned char *id, uint64_t index) {
    memcpy(ad, id, FILE_ID);
    for (int i = 0; i < 8; i++) ad[FILE_ID + i] = index >> (8 * i);
}

void block_seal(const Keys *k, const unsigned char *id, uint64_t index, const unsigned char *in,
                size_t n, unsigned char *out) {
    unsigned char ad[32];
    block_ad(ad, id, index);
    randombytes_buf(out, NONCE);
    crypto_aead_xchacha20poly1305_ietf_encrypt(out + NONCE, NULL, in, n, ad, sizeof ad, NULL, out,
                                               k->content);
}
int block_open(const Keys *k, const unsigned char *id, uint64_t index, const unsigned char *in,
               size_t n, unsigned char *out) {
    unsigned char ad[32];
    if (n < OVERHEAD) return -1;
    block_ad(ad, id, index);
    return crypto_aead_xchacha20poly1305_ietf_decrypt(out, NULL, NULL, in + NONCE, n - NONCE, ad,
                                                      sizeof ad, in, k->content)
               ? -1 : 0;
}

/* The nonce of a name is a keyed hash of the name. The same name always gives
 * the same encrypted name, so a file is found without decrypting the folder.
 * The cost: equal names in different folders look equal on disk. */
int name_seal(const Keys *k, const char *name, char out[256]) {
    size_t n = strlen(name);
    if (n > NAME_MAX_PLAIN) return -ENAMETOOLONG;
    unsigned char b[NONCE + NAME_MAX_PLAIN + TAG];
    crypto_generichash(b, NONCE, (const unsigned char *)name, n, k->names, 32);
    crypto_aead_xchacha20poly1305_ietf_encrypt(b + NONCE, NULL, (const unsigned char *)name, n,
                                               NULL, 0, NULL, b, k->names);
    sodium_bin2base64(out, 256, b, NONCE + n + TAG, sodium_base64_VARIANT_URLSAFE_NO_PADDING);
    return 0;
}
int name_open(const Keys *k, const char *enc, char out[256]) {
    unsigned char b[256];
    size_t n;
    if (sodium_base642bin(b, sizeof b, enc, strlen(enc), NULL, &n, NULL,
                          sodium_base64_VARIANT_URLSAFE_NO_PADDING) ||
        n <= NONCE + TAG || n > NONCE + NAME_MAX_PLAIN + TAG)
        return -1;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt((unsigned char *)out, NULL, NULL, b + NONCE,
                                                   n - NONCE, NULL, 0, b, k->names))
        return -1;
    out[n - NONCE - TAG] = 0;
    return 0;
}

off_t size_plain(off_t e) {
    if (e <= (off_t)HEADER) return 0;
    e -= HEADER;
    off_t rest = e % EBLOCK;
    return e / EBLOCK * BLOCK + (rest > (off_t)OVERHEAD ? rest - OVERHEAD : 0);
}
off_t size_encrypted(off_t p) {
    off_t rest = p % BLOCK;
    return HEADER + p / BLOCK * EBLOCK + (rest ? rest + OVERHEAD : 0);
}

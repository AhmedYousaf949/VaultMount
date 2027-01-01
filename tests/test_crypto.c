/* Unit tests of the encryption module (NFR-11). */
#include "crypto.h"
#include <errno.h>
#include <sodium.h>
#include <stdio.h>
#include <string.h>

static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)

int main(void) {
    CHECK(!crypto_start());
    unsigned char kf[KEYFILE_LEN], kf2[KEYFILE_LEN];
    Keys *a = keys_new(), *b = keys_new();
    CHECK(!keyfile_create(kf, "correct horse battery", 1, 8192));
    CHECK(!keyfile_open(kf, "correct horse battery", a));
    CHECK(keyfile_open(kf, "correct horse batterz", b) == -1);
    CHECK(!keyfile_rewrap(kf, "correct horse battery", "another password", kf2));
    CHECK(!keyfile_open(kf2, "another password", b));
    CHECK(!memcmp(a, b, sizeof *a)); /* new password, same file keys */
    CHECK(keyfile_open(kf2, "correct horse battery", b) == -1);
    kf[60] ^= 1;
    CHECK(keyfile_open(kf, "correct horse battery", b) == -1);

    unsigned char h[HEADER], in[BLOCK], enc[EBLOCK], enc2[EBLOCK], out[BLOCK];
    header_make(h);
    CHECK(!header_check(h));
    randombytes_buf(in, sizeof in);
    size_t sizes[] = {1, 100, 4095, 4096};
    for (int i = 0; i < 4; i++) {
        size_t n = sizes[i];
        block_seal(a, h + 8, 7, in, n, enc);
        CHECK(!block_open(a, h + 8, 7, enc, n + OVERHEAD, out) && !memcmp(in, out, n));
        CHECK(block_open(a, h + 8, 8, enc, n + OVERHEAD, out)); /* moved to another position */
        block_seal(a, h + 8, 7, in, n, enc2);
        CHECK(memcmp(enc, enc2, n + OVERHEAD)); /* new nonce for every write */
        h[8] ^= 1;
        CHECK(block_open(a, h + 8, 7, enc, n + OVERHEAD, out)); /* moved to another file */
        h[8] ^= 1;
        for (size_t at = 0; at < n + OVERHEAD; at += 37) { /* any changed byte is noticed */
            enc[at] ^= 0x80;
            CHECK(block_open(a, h + 8, 7, enc, n + OVERHEAD, out));
            enc[at] ^= 0x80;
        }
    }

    char name[200], e1[256], e2[256], back[256];
    memset(name, 'x', sizeof name);
    name[151] = 0;
    CHECK(!name_seal(a, name, e1) && strlen(e1) <= 255);
    CHECK(!name_open(a, e1, back) && !strcmp(name, back));
    name[151] = 'x', name[152] = 0;
    CHECK(name_seal(a, name, e1) == -ENAMETOOLONG);
    CHECK(!name_seal(a, "notes.txt", e1) && !name_seal(a, "notes.txt", e2) && !strcmp(e1, e2));
    CHECK(name_open(a, "vaultmount.key", back) && name_open(a, "", back));

    off_t s[] = {0, 1, 4095, 4096, 4097, 8192, 1000000};
    for (int i = 0; i < 7; i++) CHECK(size_plain(size_encrypted(s[i])) == s[i]);
    CHECK(size_plain(0) == 0);
    keys_free(a);
    keys_free(b);
    puts(bad ? "FAILED" : "ok");
    return bad;
}

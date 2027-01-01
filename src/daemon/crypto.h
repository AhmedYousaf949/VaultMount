/* Encryption: password -> key-encryption key -> master key -> file and name keys. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define BLOCK 4096u          /* plaintext bytes per block */
#define OVERHEAD 40u         /* 24-byte nonce + 16-byte tag */
#define EBLOCK (BLOCK + OVERHEAD)
#define HEADER 32u           /* magic, version, reserved, random file ID */
#define FILE_ID 24u
#define NAME_MAX_PLAIN 151   /* longest name that still fits in 255 bytes */
#define KEYFILE_LEN 104u

#define KDF_PASSES 3u
#define KDF_MEMORY (256u * 1024 * 1024)

/* Always allocated with keys_new(): locked into RAM, not in core dumps. */
typedef struct {
    unsigned char content[32];
    unsigned char names[32];
} Keys;

int crypto_start(void);
Keys *keys_new(void);
void keys_free(Keys *k); /* wipes, then frees */

/* Key file: holds the master key, encrypted with a key made from the password. */
int keyfile_create(unsigned char out[KEYFILE_LEN], const char *password,
                   uint32_t passes, uint32_t memory);
/* 0 = ok, -1 = wrong password or damaged file, -2 = out of memory */
int keyfile_open(const unsigned char in[KEYFILE_LEN], const char *password, Keys *out);
int keyfile_rewrap(const unsigned char in[KEYFILE_LEN], const char *old_pw,
                   const char *new_pw, unsigned char out[KEYFILE_LEN]);

void header_make(unsigned char h[HEADER]);
int header_check(const unsigned char h[HEADER]); /* 0 = valid */

/* out must hold n + OVERHEAD bytes */
void block_seal(const Keys *k, const unsigned char *file_id, uint64_t index,
                const unsigned char *in, size_t n, unsigned char *out);
/* n = encrypted length. Returns 0, or -1 if the block was changed or moved. */
int block_open(const Keys *k, const unsigned char *file_id, uint64_t index,
               const unsigned char *in, size_t n, unsigned char *out);

int name_seal(const Keys *k, const char *name, char out[256]);     /* 0 or -errno */
int name_open(const Keys *k, const char *enc, char out[256]);      /* 0 or -1 */

off_t size_plain(off_t encrypted);
off_t size_encrypted(off_t plain);

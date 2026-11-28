/* Wardlight: a password for a game others join, without ever keeping or
 * sending the password itself.
 *
 * What a host keeps is a salt and a "stored key" worked out from the
 * password (slowly, on purpose), from which the password cannot be read
 * back and which is not enough to get in. To come in, a client is given
 * the salt and a number made up for that one time, and answers with a
 * proof only someone who knows the password can make; the next time the
 * number is another, so a proof overheard is of no use again. This is the
 * shape of SCRAM (RFC 5802) with SHA-256, without its text format.
 *
 * It keeps out whoever does not know the password. It does not hide the
 * game's traffic, and someone who overhears one exchange can still try
 * passwords against it at home: a short or common password falls.
 *
 * SHA-256 (FIPS 180-4), HMAC (RFC 2104) and PBKDF2 (RFC 8018) are written
 * here from their specifications; the tests check them against the
 * published examples. Part of net.c: no drawing here. */

#define SECRET_HASH 32
#define SECRET_SALT 16
#define SECRET_NONCE 16
#define SECRET_ROUNDS 60000 /* how slow working a password out is: a moment on a phone, a long time for a guesser */
#define SECRET_MAX_PASSWORD 64

typedef struct {
    uint32_t h[8];
    uint8_t block[64];
    uint64_t bytes;
} Sha256;

static const uint32_t sha256_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static uint32_t sha256_turn(uint32_t v, int by) { return v >> by | v << (32 - by); }

static void sha256_block(Sha256* s, const uint8_t* p) {
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t a = sha256_turn(w[i - 15], 7) ^ sha256_turn(w[i - 15], 18) ^ w[i - 15] >> 3;
        uint32_t b = sha256_turn(w[i - 2], 17) ^ sha256_turn(w[i - 2], 19) ^ w[i - 2] >> 10;
        w[i] = w[i - 16] + a + w[i - 7] + b;
    }
    memcpy(v, s->h, sizeof v);
    for (int i = 0; i < 64; i++) {
        uint32_t e1 = sha256_turn(v[4], 6) ^ sha256_turn(v[4], 11) ^ sha256_turn(v[4], 25);
        uint32_t choose = (v[4] & v[5]) ^ (~v[4] & v[6]);
        uint32_t t1 = v[7] + e1 + choose + sha256_k[i] + w[i];
        uint32_t e0 = sha256_turn(v[0], 2) ^ sha256_turn(v[0], 13) ^ sha256_turn(v[0], 22);
        uint32_t most = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        uint32_t t2 = e0 + most;
        v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1;
        v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) s->h[i] += v[i];
}

static void sha256_start(Sha256* s) {
    static const uint32_t start[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, start, sizeof start);
    s->bytes = 0;
}

static void sha256_add(Sha256* s, const void* data, size_t n) {
    const uint8_t* p = data;
    while (n > 0) {
        size_t at = (size_t)(s->bytes % 64), take = 64 - at < n ? 64 - at : n;
        memcpy(s->block + at, p, take);
        s->bytes += take;
        p += take;
        n -= take;
        if (s->bytes % 64 == 0) sha256_block(s, s->block);
    }
}

static void sha256_end(Sha256* s, uint8_t out[SECRET_HASH]) {
    uint64_t bits = s->bytes * 8;
    uint8_t pad[72] = {0x80}, length[8];
    size_t at = (size_t)(s->bytes % 64);
    for (int i = 0; i < 8; i++) length[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_add(s, pad, at < 56 ? 56 - at : 120 - at);
    sha256_add(s, length, 8);
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 4; k++) out[i * 4 + k] = (uint8_t)(s->h[i] >> (24 - 8 * k));
}

static void sha256(const void* data, size_t n, uint8_t out[SECRET_HASH]) {
    Sha256 s;
    sha256_start(&s);
    sha256_add(&s, data, n);
    sha256_end(&s, out);
}

/* HMAC-SHA-256 of two pieces of data, one after the other (b may be NULL). */
static void hmac_sha256(const uint8_t* key, size_t key_n, const void* a, size_t a_n, const void* b, size_t b_n, uint8_t out[SECRET_HASH]) {
    uint8_t k[64] = {0}, pad[64], inner[SECRET_HASH];
    Sha256 s;
    if (key_n > 64) sha256(key, key_n, k);
    else memcpy(k, key, key_n);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    sha256_start(&s);
    sha256_add(&s, pad, 64);
    sha256_add(&s, a, a_n);
    if (b) sha256_add(&s, b, b_n);
    sha256_end(&s, inner);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    sha256_start(&s);
    sha256_add(&s, pad, 64);
    sha256_add(&s, inner, sizeof inner);
    sha256_end(&s, out);
    memset(k, 0, sizeof k);
    memset(pad, 0, sizeof pad);
}

/* PBKDF2 with HMAC-SHA-256, one block of output: the password worked over
 * [rounds] times with the salt. */
static void pbkdf2_sha256(const char* password, const uint8_t* salt, size_t salt_n, int rounds, uint8_t out[SECRET_HASH]) {
    static const uint8_t first[4] = {0, 0, 0, 1};
    uint8_t u[SECRET_HASH];
    size_t n = strlen(password);
    hmac_sha256((const uint8_t*)password, n, salt, salt_n, first, sizeof first, u);
    memcpy(out, u, SECRET_HASH);
    for (int i = 1; i < rounds; i++) {
        hmac_sha256((const uint8_t*)password, n, u, sizeof u, NULL, 0, u);
        for (int k = 0; k < SECRET_HASH; k++) out[k] ^= u[k];
    }
    memset(u, 0, sizeof u);
}

/* Bytes nobody could guess, from the system. Returns 0 when it has none to
 * give (then no password can be set or asked for). */
static int secret_random(uint8_t* out, size_t n) {
#ifdef _WIN32
    BOOLEAN NTAPI SystemFunction036(PVOID, ULONG); /* RtlGenRandom, in advapi32 */
    return SystemFunction036(out, (ULONG)n) != 0;
#else
    FILE* f = fopen("/dev/urandom", "rb");
    if (!f) return 0;
    size_t got = fread(out, 1, n, f);
    fclose(f);
    return got == n;
#endif
}

/* What a host keeps of a password. */
typedef struct {
    int set;
    int32_t rounds;
    uint8_t salt[SECRET_SALT];
    uint8_t stored[SECRET_HASH]; /* SHA-256 of the client key */
} Secret;

/* The client key: what only the password (with the host's salt) gives. */
static void secret_client_key(const char* password, const uint8_t salt[SECRET_SALT], int rounds, uint8_t key[SECRET_HASH]) {
    uint8_t salted[SECRET_HASH];
    pbkdf2_sha256(password, salt, SECRET_SALT, rounds, salted);
    hmac_sha256(salted, sizeof salted, "Client Key", 10, NULL, 0, key);
    memset(salted, 0, sizeof salted);
}

/* Makes what a host keeps of password, with a new salt. An empty password
 * is none (s->set 0). Returns 0 when the system gave no random bytes. */
static int secret_set(Secret* s, const char* password) {
    uint8_t key[SECRET_HASH];
    memset(s, 0, sizeof *s);
    if (!password || !password[0]) return 1;
    if (!secret_random(s->salt, sizeof s->salt)) return 0;
    s->rounds = SECRET_ROUNDS;
    secret_client_key(password, s->salt, s->rounds, key);
    sha256(key, sizeof key, s->stored);
    memset(key, 0, sizeof key);
    s->set = 1;
    return 1;
}

/* What the proof is made over: this one time's numbers and who asks. */
static void secret_signature(const uint8_t stored[SECRET_HASH], const uint8_t host_nonce[SECRET_NONCE],
                             const uint8_t client_nonce[SECRET_NONCE], uint64_t id, uint8_t out[SECRET_HASH]) {
    uint8_t message[SECRET_NONCE * 2 + sizeof id];
    memcpy(message, host_nonce, SECRET_NONCE);
    memcpy(message + SECRET_NONCE, client_nonce, SECRET_NONCE);
    memcpy(message + SECRET_NONCE * 2, &id, sizeof id);
    hmac_sha256(stored, SECRET_HASH, message, sizeof message, NULL, 0, out);
}

/* A client's answer to a host's salt, rounds and nonce. */
static void secret_prove(const char* password, const uint8_t salt[SECRET_SALT], int rounds, const uint8_t host_nonce[SECRET_NONCE],
                         const uint8_t client_nonce[SECRET_NONCE], uint64_t id, uint8_t proof[SECRET_HASH]) {
    uint8_t key[SECRET_HASH], stored[SECRET_HASH], signature[SECRET_HASH];
    secret_client_key(password, salt, rounds, key);
    sha256(key, sizeof key, stored);
    secret_signature(stored, host_nonce, client_nonce, id, signature);
    for (int i = 0; i < SECRET_HASH; i++) proof[i] = key[i] ^ signature[i];
    memset(key, 0, sizeof key);
}

/* Whether proof could only come from someone who knows the password. */
static int secret_check(const Secret* s, const uint8_t host_nonce[SECRET_NONCE], const uint8_t client_nonce[SECRET_NONCE], uint64_t id,
                        const uint8_t proof[SECRET_HASH]) {
    uint8_t signature[SECRET_HASH], key[SECRET_HASH], stored[SECRET_HASH], differ = 0;
    if (!s->set) return 0;
    secret_signature(s->stored, host_nonce, client_nonce, id, signature);
    for (int i = 0; i < SECRET_HASH; i++) key[i] = proof[i] ^ signature[i];
    sha256(key, sizeof key, stored);
    for (int i = 0; i < SECRET_HASH; i++) differ |= stored[i] ^ s->stored[i]; /* every byte looked at, right or wrong */
    return differ == 0;
}

/* What a host keeps, as a line of text for a file and back: "wardlight-1",
 * the rounds, the salt and the stored key. Never the password. */
__attribute__((unused)) static void secret_write(const Secret* s, char* out, size_t size) {
    char salt[SECRET_SALT * 2 + 1], stored[SECRET_HASH * 2 + 1];
    for (int i = 0; i < SECRET_SALT; i++) snprintf(salt + i * 2, 3, "%02x", s->salt[i]);
    for (int i = 0; i < SECRET_HASH; i++) snprintf(stored + i * 2, 3, "%02x", s->stored[i]);
    snprintf(out, size, "wardlight-1 %d %s %s\n", (int)s->rounds, salt, stored);
}

__attribute__((unused)) static int secret_read(Secret* s, const char* line) {
    char salt[SECRET_SALT * 2 + 2], stored[SECRET_HASH * 2 + 2];
    int rounds = 0;
    memset(s, 0, sizeof *s);
    if (sscanf(line, "wardlight-1 %d %33s %65s", &rounds, salt, stored) != 3) return 0;
    if (rounds < 1000 || rounds > 10000000 || strlen(salt) != SECRET_SALT * 2 || strlen(stored) != SECRET_HASH * 2) return 0;
    for (int i = 0; i < SECRET_SALT + SECRET_HASH; i++) {
        const char* hex = i < SECRET_SALT ? salt + i * 2 : stored + (i - SECRET_SALT) * 2;
        unsigned v = 0;
        if (!isxdigit((unsigned char)hex[0]) || !isxdigit((unsigned char)hex[1]) || sscanf(hex, "%2x", &v) != 1) return 0;
        if (i < SECRET_SALT) s->salt[i] = (uint8_t)v;
        else s->stored[i - SECRET_SALT] = (uint8_t)v;
    }
    s->rounds = rounds;
    s->set = 1;
    return 1;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Downloads the iPhone 14 iOS members iDroid installs, from Apple's IPSW. */
#define _FILE_OFFSET_BITS 64
#include <errno.h>
#include <sys/stat.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include "progress_bar.h"

static int64_t downloaded;
#define DOWNLOAD_TOTAL (51588LL + 2415919104LL + 8388608000LL)

static void note_downloaded(int64_t n) {
    downloaded += n;
    linarium_show("Downloading iOS", (double)downloaded / (double)DOWNLOAD_TOTAL);
}

#define HOST "updates.cdn-apple.com"
#define PATH_IPSW \
    "/2026FallFCS/c88fcdd7-5c0b-4f57-81f3-42fc081327fc/" \
    "iPhone14,7_27.2.1_24B156_Restore.ipsw"
#define IPSW_SIZE 11435790353LL
#define CA_FILE "/etc/ssl/certs/ca-certificates.crt"

static const char *k_names[] = {
    "Firmware/all_flash/DeviceTree.d27ap.im4p",
    "141-09773-235.dmg.aea",
    "141-10327-223.dmg.aea",
};
static const int64_t k_sizes[] = {51588, 2415919104, 8388608000};
#define NMEM 3

struct member {
    char name[256];
    int method;
    uint32_t crc;
    int64_t compressed;
    int64_t size;
    int64_t header;
    int64_t data;
};

static void die(const char *msg) {
    fprintf(stderr, "Linarium: %s\n", msg);
    exit(1);
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static int https_open(mbedtls_ssl_context *ssl, mbedtls_ssl_config *conf, mbedtls_net_context *net,
                      mbedtls_x509_crt *cacert, mbedtls_ctr_drbg_context *drbg, mbedtls_entropy_context *entropy) {
    char err[128];
    mbedtls_net_init(net);
    mbedtls_ssl_init(ssl);
    mbedtls_ssl_config_init(conf);
    mbedtls_x509_crt_init(cacert);
    mbedtls_ctr_drbg_init(drbg);
    mbedtls_entropy_init(entropy);
    if (mbedtls_ctr_drbg_seed(drbg, mbedtls_entropy_func, entropy, (const unsigned char *)"linarium", 8) != 0)
        die("could not seed the TLS random source");
    if (mbedtls_x509_crt_parse_file(cacert, CA_FILE) < 0)
        die("could not read the TLS certificate bundle");
    if (mbedtls_net_connect(net, HOST, "443", MBEDTLS_NET_PROTO_TCP) != 0)
        die("could not connect to Apple");
    if (mbedtls_ssl_config_defaults(conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) != 0)
        die("could not prepare TLS");
    mbedtls_ssl_conf_authmode(conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(conf, cacert, NULL);
    mbedtls_ssl_conf_rng(conf, mbedtls_ctr_drbg_random, drbg);
    if (mbedtls_ssl_setup(ssl, conf) != 0 || mbedtls_ssl_set_hostname(ssl, HOST) != 0)
        die("could not start TLS");
    mbedtls_ssl_set_bio(ssl, net, mbedtls_net_send, mbedtls_net_recv, NULL);
    int rc;
    while ((rc = mbedtls_ssl_handshake(ssl)) != 0) {
        if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
            mbedtls_strerror(rc, err, sizeof err);
            fprintf(stderr, "Linarium: TLS handshake failed: %s\n", err);
            exit(1);
        }
    }
    return 0;
}

static void https_close(mbedtls_ssl_context *ssl, mbedtls_ssl_config *conf, mbedtls_net_context *net,
                        mbedtls_x509_crt *cacert, mbedtls_ctr_drbg_context *drbg, mbedtls_entropy_context *entropy) {
    mbedtls_ssl_close_notify(ssl);
    mbedtls_net_free(net);
    mbedtls_x509_crt_free(cacert);
    mbedtls_ssl_free(ssl);
    mbedtls_ssl_config_free(conf);
    mbedtls_ctr_drbg_free(drbg);
    mbedtls_entropy_free(entropy);
}

/* Reads one HTTPS response. header_out receives the headers. Body goes to out, or into mem when out is NULL. */
static int https_range(const char *range, uint8_t **mem, size_t *mem_len, FILE *out, int64_t expect_body) {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_net_context net;
    mbedtls_x509_crt cacert;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_entropy_context entropy;
    char req[1024];
    int n = snprintf(req, sizeof req,
                     "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: Linarium\r\nAccept-Encoding: identity\r\n"
                     "Range: %s\r\nConnection: close\r\n\r\n",
                     PATH_IPSW, HOST, range);
    if (n < 0 || n >= (int)sizeof req) die("request does not fit");
    https_open(&ssl, &conf, &net, &cacert, &drbg, &entropy);
    for (int off = 0; off < n;) {
        int w = mbedtls_ssl_write(&ssl, (const unsigned char *)req + off, (size_t)(n - off));
        if (w == MBEDTLS_ERR_SSL_WANT_READ || w == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (w <= 0) die("could not send the request to Apple");
        off += w;
    }
    char hdr[8192];
    size_t hlen = 0;
    int body_from = -1;
    while (body_from < 0) {
        if (hlen + 1 >= sizeof hdr) die("Apple's response header is too long");
        int r = mbedtls_ssl_read(&ssl, (unsigned char *)hdr + hlen, 1);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) die("Apple closed the connection before the header ended");
        hlen += (size_t)r;
        if (hlen >= 4 && memcmp(hdr + hlen - 4, "\r\n\r\n", 4) == 0) body_from = (int)hlen;
    }
    hdr[hlen] = 0;
    if (strncmp(hdr, "HTTP/1.1 206", 12) != 0 && strncmp(hdr, "HTTP/1.0 206", 12) != 0) {
        fprintf(stderr, "Linarium: Apple answered %.12s\n", hdr);
        exit(1);
    }
    const char *cr = strstr(hdr, "Content-Range:");
    if (cr) {
        const char *slash = strchr(cr, '/');
        if (slash) {
            long long total = strtoll(slash + 1, NULL, 10);
            if (total != 0 && total != IPSW_SIZE) die("the firmware on Apple's server is not the expected one");
        }
    }
    int64_t left = expect_body;
    uint8_t buf[1 << 16];
    if (mem) {
        *mem = malloc((size_t)expect_body);
        if (!*mem) die("out of memory");
        *mem_len = 0;
    }
    while (left > 0) {
        size_t chunk = sizeof buf;
        if ((int64_t)chunk > left) chunk = (size_t)left;
        int r = mbedtls_ssl_read(&ssl, buf, chunk);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == 0) break;
        if (r < 0) die("the download from Apple stopped");
        if (mem) {
            memcpy(*mem + *mem_len, buf, (size_t)r);
            *mem_len += (size_t)r;
        } else if (fwrite(buf, 1, (size_t)r, out) != (size_t)r) {
            if (errno == ENOSPC) die("not enough free storage (the iOS firmware needs about 50 GB)");
            die("could not write the firmware");
        } else {
            note_downloaded(r);
        }
        left -= r;
    }
    https_close(&ssl, &conf, &net, &cacert, &drbg, &entropy);
    if (left != 0) die("Apple sent a short reply");
    return 0;
}

static void base_name(const char *path, char *out, size_t n) {
    const char *s = strrchr(path, '/');
    snprintf(out, n, "%s", s ? s + 1 : path);
}

static uint32_t crc_file(FILE *f) {
    uint8_t buf[1 << 20];
    uint32_t crc = crc32(0, Z_NULL, 0);
    rewind(f);
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) crc = crc32(crc, buf, (uInt)n);
    return crc;
}

static void load_plan(struct member *plan) {
    uint8_t *tail = NULL;
    size_t tail_len = 0;
    https_range("bytes=-65536", &tail, &tail_len, NULL, 65536);
    int eocd = -1;
    for (int i = (int)tail_len - 22; i >= 0; i--) {
        if (rd32(tail + i) == 0x06054b50) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) die("the download is not a zip archive");
    uint64_t cd_size = rd32(tail + eocd + 12);
    uint64_t cd_off = rd32(tail + eocd + 16);
    if (cd_off == 0xffffffffu || cd_size == 0xffffffffu) {
        int loc = eocd - 20;
        if (loc < 0 || rd32(tail + loc) != 0x07064b50) die("the archive has no ZIP64 end record");
        uint64_t z = rd64(tail + loc + 8);
        free(tail);
        char range[64];
        snprintf(range, sizeof range, "bytes=%llu-%llu", (unsigned long long)z, (unsigned long long)(z + 55));
        https_range(range, &tail, &tail_len, NULL, 56);
        if (rd32(tail) != 0x06064b50) die("bad ZIP64 end record");
        cd_size = rd64(tail + 40);
        cd_off = rd64(tail + 48);
    }
    free(tail);
    if (cd_size > (16u << 20)) die("the archive's directory is too large");
    uint8_t *cd = NULL;
    size_t cd_len = 0;
    char range[80];
    snprintf(range, sizeof range, "bytes=%llu-%llu", (unsigned long long)cd_off,
             (unsigned long long)(cd_off + cd_size - 1));
    https_range(range, &cd, &cd_len, NULL, (int64_t)cd_size);
    int found = 0;
    for (size_t p = 0; p + 46 <= cd_len && rd32(cd + p) == 0x02014b50;) {
        int method = cd[p + 10] | (cd[p + 11] << 8);
        uint32_t crc = rd32(cd + p + 16);
        uint64_t comp = rd32(cd + p + 20);
        uint64_t size = rd32(cd + p + 24);
        int name_len = cd[p + 28] | (cd[p + 29] << 8);
        int extra_len = cd[p + 30] | (cd[p + 31] << 8);
        int comment_len = cd[p + 32] | (cd[p + 33] << 8);
        uint64_t header = rd32(cd + p + 42);
        char name[256];
        if (name_len <= 0 || name_len >= (int)sizeof name) die("bad member name");
        memcpy(name, cd + p + 46, (size_t)name_len);
        name[name_len] = 0;
        for (int e = (int)p + 46 + name_len; e + 4 <= (int)p + 46 + name_len + extra_len;) {
            int id = cd[e] | (cd[e + 1] << 8);
            int len = cd[e + 2] | (cd[e + 3] << 8);
            if (id == 1) {
                int f = e + 4;
                if (size == 0xffffffffu) {
                    size = rd64(cd + f);
                    f += 8;
                }
                if (comp == 0xffffffffu) {
                    comp = rd64(cd + f);
                    f += 8;
                }
                if (header == 0xffffffffu) header = rd64(cd + f);
            }
            e += 4 + len;
        }
        for (int i = 0; i < NMEM; i++) {
            if (strcmp(name, k_names[i]) != 0) continue;
            if ((int64_t)comp != k_sizes[i] || (method != 0 && method != 8)) die("a firmware member is not the expected one");
            if (found >= NMEM) die("the archive repeated a firmware member");
            struct member *m = &plan[found++];
            snprintf(m->name, sizeof m->name, "%s", name);
            m->method = method;
            m->crc = crc;
            m->compressed = (int64_t)comp;
            m->size = (int64_t)size;
            m->header = (int64_t)header;
            m->data = 0;
        }
        p += (size_t)(46 + name_len + extra_len + comment_len);
    }
    free(cd);
    if (found != NMEM) die("the archive lacks a member the install needs");
    for (int i = 0; i < NMEM; i++) {
        uint8_t *local = NULL;
        size_t local_len = 0;
        snprintf(range, sizeof range, "bytes=%llu-%llu", (unsigned long long)plan[i].header,
                 (unsigned long long)(plan[i].header + 29));
        https_range(range, &local, &local_len, NULL, 30);
        if (rd32(local) != 0x04034b50) die("bad local header");
        int name_len = local[26] | (local[27] << 8);
        int extra_len = local[28] | (local[29] << 8);
        plan[i].data = plan[i].header + 30 + name_len + extra_len;
        free(local);
    }
}

static void download_one(const struct member *m, const char *dir) {
    char base[256], path[512], part[520];
    base_name(m->name, base, sizeof base);
    snprintf(path, sizeof path, "%s/%s", dir, base);
    snprintf(part, sizeof part, "%s.part", path);
    if (access(path, F_OK) == 0) {
        fprintf(stderr, "Linarium: %s already downloaded\n", base);
        note_downloaded(m->compressed);
        return;
    }
    FILE *out = fopen(part, "ab");
    if (!out) die("could not create the firmware file");
    if (fseeko(out, 0, SEEK_END) != 0) die("could not measure the partial download");
    int64_t have = ftello(out);
    if (have > m->compressed) {
        fclose(out);
        unlink(part);
        have = 0;
        out = fopen(part, "wb");
        if (!out) die("could not restart the firmware file");
    }
    if (have > 0) note_downloaded(have);
    if (have < m->compressed) {
        fprintf(stderr, "Linarium: downloading %s from Apple (%lld bytes)\n", base, (long long)m->compressed);
        char range[80];
        snprintf(range, sizeof range, "bytes=%lld-%lld", (long long)(m->data + have),
                 (long long)(m->data + m->compressed - 1));
        https_range(range, NULL, NULL, out, m->compressed - have);
    }
    fflush(out);
    if (m->method == 8) {
        if (m->size > (16 << 20)) die("a compressed member is too large");
        if (fseeko(out, 0, SEEK_SET) != 0) die("could not reread a compressed member");
        uint8_t *raw = malloc((size_t)m->compressed);
        uint8_t *plain = malloc((size_t)m->size);
        if (!raw || !plain) die("out of memory");
        if (fread(raw, 1, (size_t)m->compressed, out) != (size_t)m->compressed) die("short compressed member");
        z_stream z;
        memset(&z, 0, sizeof z);
        z.next_in = raw;
        z.avail_in = (uInt)m->compressed;
        z.next_out = plain;
        z.avail_out = (uInt)m->size;
        if (inflateInit2(&z, -15) != Z_OK) die("could not inflate a member");
        int ir = inflate(&z, Z_FINISH);
        inflateEnd(&z);
        if (ir != Z_STREAM_END || z.total_out != (uLong)m->size) die("a compressed member did not inflate");
        if (crc32(crc32(0, Z_NULL, 0), plain, (uInt)m->size) != m->crc) die("a firmware member failed its checksum");
        fclose(out);
        out = fopen(part, "wb");
        if (!out || fwrite(plain, 1, (size_t)m->size, out) != (size_t)m->size) die("could not write an inflated member");
        free(raw);
        free(plain);
    } else if (crc_file(out) != m->crc) {
        fclose(out);
        unlink(part);
        die("a firmware member failed its checksum");
    }
    if (fflush(out) != 0 || fsync(fileno(out)) != 0) die("could not store the firmware");
    fclose(out);
    if (rename(part, path) != 0) die("could not finish a firmware file");
    fprintf(stderr, "Linarium: %s downloaded\n", base);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "/var/ivm/firmware";
    if (mkdir(dir, 0755) != 0 && errno != EEXIST) die("could not create the firmware directory");
    setvbuf(stderr, NULL, _IONBF, 0);
    linarium_show("Downloading iOS", 0);
    fprintf(stderr, "Linarium: fetching iOS 27.2.1 for iPhone14,7 from Apple\n");
    struct member plan[NMEM];
    memset(plan, 0, sizeof plan);
    load_plan(plan);
    for (int i = 0; i < NMEM; i++) download_one(&plan[i], dir);
    fprintf(stderr, "Linarium: Apple firmware downloaded\n");
    return 0;
}

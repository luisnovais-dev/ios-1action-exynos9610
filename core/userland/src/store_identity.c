/*
 * store_identity: the persistent synthetic store identity for the troika, in the userland
 * (there is no Python on the phone). Same file format as core/tools/store-identity.py:
 *
 *   STATE_DIR (default /private/var/hakios-store)
 *     identity.json  0600 in a 0700 directory:
 *       version, device_uuid (random v4), store_guid (12 random hex), presentation "mac",
 *       provisioned {anisette, store, icloud-qualification, fairplay-authorization}
 *
 *   store_identity [--state DIR] --ensure         create only if missing (idempotent; for boot)
 *   store_identity [--state DIR] --init           create; refuse if it already exists
 *   store_identity [--state DIR] --show           print the state (GUID only as suffix)
 *   store_identity [--state DIR] --mark LAYER     mark one layer provisioned
 *
 * The identity is generated here, never copied from a real device; the GUID is never printed
 * whole. inject_store.c reads the same file (AMSDevice/SSDevice GUID hooks).
 * NOT TRIED ON A PHONE. Compiles for arm64-apple-ios16.5 and for the host (host test).
 */
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_STATE "/private/var/hakios-store"
#define IDENTITY_FILE "identity.json"

static const char *const layers[] = {"anisette", "store", "icloud-qualification", "fairplay-authorization"};
#define NLAYERS ((int)(sizeof(layers) / sizeof(layers[0])))

static void random_bytes(unsigned char *out, size_t n)
{
    size_t got = 0;
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        while (got < n) {
            ssize_t r = read(fd, out + got, n - got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        close(fd);
    }
    while (got < n) {
        out[got++] = (unsigned char)(rand() & 0xff);
    }
}

static void hex_of(const unsigned char *bytes, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[i * 2] = d[bytes[i] >> 4];
        out[i * 2 + 1] = d[bytes[i] & 15];
    }
    out[n * 2] = 0;
}

static int read_whole(const char *path, char *buf, size_t room, size_t *out_len)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    size_t n = 0;
    while (n + 1 < room) {
        ssize_t r = read(fd, buf + n, room - 1 - n);
        if (r <= 0) break;
        n += (size_t)r;
    }
    close(fd);
    buf[n] = 0;
    if (out_len) *out_len = n;
    return 0;
}

static void identity_path(const char *state, char *out, size_t room)
{
    snprintf(out, room, "%s/%s", state, IDENTITY_FILE);
}

/* appstored (uid 501, mobile) reads identity.json through inject_store.c; the boot job that runs
 * store_identity is root, so hand the directory and the file to mobile when we are root. The
 * FairPlay engine's own files live below <state>/fairplay/ and stay owned by whoever runs fpdec. */
static void hand_to_mobile(const char *path)
{
    if (geteuid() == 0) {
        if (chown(path, 501, 501) != 0) {
            fprintf(stderr, "store_identity: chown %s: %s\n", path, strerror(errno));
        }
    }
}

static int mkdir_private(const char *state)
{
    if (mkdir(state, 0700) != 0) {
        if (errno != EEXIST) return -1;
    }
    if (chmod(state, 0700) != 0) return -1;
    hand_to_mobile(state);
    return 0;
}

static int write_identity(const char *state, bool force_refuse)
{
    char path[512];
    char tmp[520];
    char uu[37], guid[13];
    unsigned char raw[20];
    int fd;
    char body[1024];

    identity_path(state, path, sizeof(path));
    if (force_refuse && access(path, F_OK) == 0) {
        fprintf(stderr, "store_identity: identity already exists; refusing to overwrite\n");
        return 2;
    }
    if (mkdir_private(state) != 0) {
        fprintf(stderr, "store_identity: %s: %s\n", state, strerror(errno));
        return 2;
    }
    random_bytes(raw, 10);
    hex_of(raw, 6, guid);
    /* random v4 uuid: 16 bytes with version/variant nibbles */
    unsigned char u[16];
    random_bytes(u, 16);
    u[6] = (unsigned char)((u[6] & 0x0f) | 0x40);
    u[8] = (unsigned char)((u[8] & 0x3f) | 0x80);
    char hx[33];
    hex_of(u, 16, hx);
    snprintf(uu, sizeof(uu), "%.8s-%.4s-%.4s-%.4s-%.12s", hx, hx + 8, hx + 12, hx + 16, hx + 20);
    snprintf(body, sizeof(body),
             "{\n"
             "  \"device_uuid\": \"%s\",\n"
             "  \"presentation\": \"mac\",\n"
             "  \"provisioned\": {\n"
             "    \"anisette\": false,\n"
             "    \"fairplay-authorization\": false,\n"
             "    \"icloud-qualification\": false,\n"
             "    \"store\": false\n"
             "  },\n"
             "  \"store_guid\": \"%s\",\n"
             "  \"version\": 1\n"
             "}\n",
             uu, guid);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    unlink(tmp);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        fprintf(stderr, "store_identity: %s: %s\n", tmp, strerror(errno));
        return 2;
    }
    if (write(fd, body, strlen(body)) != (ssize_t)strlen(body) || close(fd) != 0) {
        fprintf(stderr, "store_identity: write %s failed\n", tmp);
        unlink(tmp);
        return 2;
    }
    chmod(tmp, 0600);
    if (rename(tmp, path) != 0) {
        fprintf(stderr, "store_identity: rename: %s\n", strerror(errno));
        unlink(tmp);
        return 2;
    }
    hand_to_mobile(path);
    printf("identity created in %s (guid ...%s)\n", state, guid + 8);
    return 0;
}

/* Finds the string value of a top-level key in the tiny known JSON. */
static bool value_of(const char *buf, const char *key, char *out, size_t room)
{
    char needle[80];
    const char *p, *q;
    size_t n;

    snprintf(needle, sizeof(needle), "\"%s\"", key);
    p = strstr(buf, needle);
    if (p == NULL) return false;
    p += strlen(needle);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != '"') return false;
    p++;
    q = strchr(p, '"');
    if (q == NULL) return false;
    n = (size_t)(q - p);
    if (n >= room) n = room - 1;
    memcpy(out, p, n);
    out[n] = 0;
    return true;
}

static int show_identity(const char *state)
{
    char path[512], buf[2048];
    char guid[16] = "", pres[32] = "";

    identity_path(state, path, sizeof(path));
    if (read_whole(path, buf, sizeof(buf), NULL) != 0) {
        fprintf(stderr, "store_identity: no readable identity in %s\n", state);
        return 2;
    }
    (void)value_of(buf, "presentation", pres, sizeof(pres));
    if (value_of(buf, "store_guid", guid, sizeof(guid))) {
        size_t n = strlen(guid);
        printf("store guid: ...%s (whole value stays in the file)\n", n >= 4 ? guid + n - 4 : guid);
    }
    printf("presentation: %s\n", pres[0] ? pres : "?");
    for (int i = 0; i < NLAYERS; i++) {
        /* provisioned.<layer> lookup: find the layer key after "provisioned" */
        const char *prov = strstr(buf, "\"provisioned\"");
        bool on = false;
        if (prov != NULL) {
            char needle[80];
            snprintf(needle, sizeof(needle), "\"%s\"", layers[i]);
            const char *p = strstr(prov, needle);
            if (p != NULL) {
                p += strlen(needle);
                const char *colon = strchr(p, ':');
                if (colon != NULL) {
                    p = colon + 1;
                    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
                    on = strncmp(p, "true", 4) == 0;
                }
            }
        }
        printf("  %-24s %s\n", layers[i], on ? "provisioned" : "not yet");
    }
    return 0;
}

static int mark_layer(const char *state, const char *layer)
{
    char path[512], buf[4096], out[4096];
    int idx = -1;

    for (int i = 0; i < NLAYERS; i++) {
        if (strcmp(layers[i], layer) == 0) idx = i;
    }
    if (idx < 0) {
        fprintf(stderr, "store_identity: unknown layer %s\n", layer);
        return 2;
    }
    identity_path(state, path, sizeof(path));
    if (read_whole(path, buf, sizeof(buf), NULL) != 0) {
        fprintf(stderr, "store_identity: no readable identity in %s\n", state);
        return 2;
    }
    /* Replace the false of this layer inside the provisioned object with true, if present. */
    const char *prov = strstr(buf, "\"provisioned\"");
    if (prov == NULL) return 2;
    char needle[80];
    snprintf(needle, sizeof(needle), "\"%s\"", layer);
    const char *p = strstr(prov, needle);
    if (p == NULL) return 2;
    const char *colon = strchr(p, ':');
    if (colon == NULL) return 2;
    const char *v = colon + 1;
    while (*v == ' ' || *v == '\t' || *v == '\n' || *v == '\r') v++;
    if (strncmp(v, "false", 5) == 0) {
        size_t before = (size_t)(v - buf);
        size_t after = strlen(v + 5);
        if (before + 4 + after + 1 > sizeof(out)) return 2;
        memcpy(out, buf, before);
        memcpy(out + before, "true", 4);
        memcpy(out + before + 4, v + 5, after + 1);
        snprintf(buf, sizeof(buf), "%s", out);
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd < 0) return 2;
        ssize_t w = write(fd, buf, strlen(buf));
        close(fd);
        chmod(path, 0600);
        hand_to_mobile(path);
        if (w != (ssize_t)strlen(buf)) return 2;
    }
    printf("%s: provisioned\n", layer);
    return 0;
}

int main(int argc, char **argv)
{
    const char *state = DEFAULT_STATE;
    const char *cmd = NULL;
    const char *arg = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--state") == 0 && i + 1 < argc) {
            state = argv[++i];
        } else if (cmd == NULL) {
            cmd = argv[i];
        } else if (arg == NULL) {
            arg = argv[i];
        }
    }
    if (cmd == NULL) {
        fprintf(stderr, "usage: store_identity [--state DIR] (--ensure | --init | --show | --mark LAYER)\n");
        return 2;
    }
    if (strcmp(cmd, "--ensure") == 0) {
        char path[512];
        identity_path(state, path, sizeof(path));
        if (access(path, F_OK) == 0) {
            /* already there: leave the contents, but make sure mobile can read what an older
             * root-owned run left behind */
            hand_to_mobile(state);
            hand_to_mobile(path);
            return 0;
        }
        return write_identity(state, false);
    }
    if (strcmp(cmd, "--init") == 0) return write_identity(state, true);
    if (strcmp(cmd, "--show") == 0) return show_identity(state);
    if (strcmp(cmd, "--mark") == 0 && arg != NULL) return mark_layer(state, arg);
    fprintf(stderr, "store_identity: unknown command\n");
    return 2;
}

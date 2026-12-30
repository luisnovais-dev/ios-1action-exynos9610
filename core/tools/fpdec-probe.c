/*
 * fpdec-probe: a tiny loopback HTTP client for the fpdec daemon (127.0.0.1:6968), used by the
 * device test list (rc.jobs) because the redwood ramdisk has no shell or curl.
 *
 * usage: fpdec-probe METHOD PATH [BODYFILE] [--port N]
 *   fpdec-probe GET /v1/fairplay/status
 *   fpdec-probe GET "/v1/fairplay/verified?sha256=<64 hex>"
 *   fpdec-probe POST /v1/fairplay/erase
 *   fpdec-probe POST /v1/fairplay/import /redwood/share/fp/exported.fpauth
 * Prints the response's status line and body (headers are ignored). Exit 0 if the status was 2xx
 * or 4xx (the server answered), 1 if it could not connect or the answer was malformed.
 * Not part of the image by default; compile for arm64-apple-ios16.5 and put it in /redwood/bin.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static int send_all(int fd, const char *data, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = send(fd, data + off, len - off, 0);
        if (n <= 0) return -1;
        off += (size_t)n;
    }
    return 0;
}

/* File helpers for the device test list: the redwood runner has no shell, so the test commands
 * append their stdout/stderr to a private file (">> FILE") and this tool prints it once, when the
 * boot-time console has calmed down. */
static int show_file(const char *path, int truncate)
{
    if (truncate) {
        FILE *f = fopen(path, "wb");
        if (f == NULL) {
            fprintf(stderr, "fpdec-probe: %s: %s\n", path, strerror(errno));
            return 1;
        }
        fclose(f);
        printf("fpdec-probe: truncated %s\n", path);
        return 0;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "fpdec-probe: %s: %s\n", path, strerror(errno));
        return 1;
    }
    printf("===== begin %s =====\n", path);
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) fwrite(buf, 1, n, stdout);
    fclose(f);
    printf("\n===== end %s =====\n", path);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && (strcmp(argv[1], "--show") == 0 || strcmp(argv[1], "--truncate") == 0)) {
        if (argc < 3) {
            fprintf(stderr, "usage: fpdec-probe --show FILE | --truncate FILE\n");
            return 2;
        }
        return show_file(argv[2], strcmp(argv[1], "--truncate") == 0);
    }
    if (argc < 3) {
        fprintf(stderr, "usage: fpdec-probe METHOD PATH [BODYFILE] [--port N]\n");
        return 2;
    }
    const char *method = argv[1];
    const char *path = argv[2];
    const char *bodyfile = NULL;
    const char *outfile = NULL;
    int port = 6968;
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            outfile = argv[++i];
        } else if (bodyfile == NULL) {
            bodyfile = argv[i];
        }
    }
    unsigned char *body = NULL;
    size_t body_len = 0;
    if (bodyfile != NULL) {
        FILE *f = fopen(bodyfile, "rb");
        if (f == NULL) {
            fprintf(stderr, "fpdec-probe: %s: %s\n", bodyfile, strerror(errno));
            return 2;
        }
        if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 2; }
        long size = ftell(f);
        if (size < 0 || size > 8 * 1024 * 1024) { fclose(f); return 2; }
        rewind(f);
        body = malloc((size_t)size + 1);
        if (body == NULL) { fclose(f); return 2; }
        body_len = fread(body, 1, (size_t)size, f);
        fclose(f);
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return 1; }
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "fpdec-probe: connect 127.0.0.1:%d: %s\n", port, strerror(errno));
        close(fd);
        return 1;
    }
    char head[1024];
    int n = snprintf(head, sizeof(head),
                     "%s %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nConnection: close\r\nContent-Length: %zu\r\n\r\n",
                     method, path, port, body_len);
    if (n < 0 || (size_t)n >= sizeof(head) || send_all(fd, head, (size_t)n) != 0 ||
        (body_len > 0 && send_all(fd, (const char *)body, body_len) != 0)) {
        fprintf(stderr, "fpdec-probe: send failed\n");
        close(fd);
        return 1;
    }
    size_t cap = 65536, len = 0;
    char *response = malloc(cap);
    if (response == NULL) { close(fd); return 1; }
    for (;;) {
        if (len + 4096 > cap) {
            cap *= 2;
            char *grown = realloc(response, cap);
            if (grown == NULL) break;
            response = grown;
        }
        ssize_t r = recv(fd, response + len, cap - len, 0);
        if (r <= 0) break;
        len += (size_t)r;
    }
    close(fd);
    response[len] = 0;
    char *split = strstr(response, "\r\n\r\n");
    if (split == NULL) {
        fprintf(stderr, "fpdec-probe: malformed answer\n");
        free(response);
        return 1;
    }
    *split = 0;
    const char *body_out = split + 4;
    size_t body_out_len = len - (size_t)(body_out - response);
    char *line_end = strstr(response, "\r\n");
    if (line_end != NULL) *line_end = 0;
    if (outfile != NULL) {
        FILE *f = fopen(outfile, "wb");
        if (f == NULL) {
            fprintf(stderr, "fpdec-probe: %s: %s\n", outfile, strerror(errno));
            free(body);
            free(response);
            return 1;
        }
        if (body_out_len > 0) fwrite(body_out, 1, body_out_len, f);
        fclose(f);
        printf("fpdec-probe: %s %s -> %s (%zu bytes)\n", method, path, outfile, body_out_len);
    } else {
        printf("fpdec-probe: %s %s\n", method, path);
        printf("%s\n", response);
        fwrite(body_out, 1, body_out_len, stdout);
        if (body_out_len == 0 || body_out[body_out_len - 1] != '\n') printf("\n");
    }
    int status = atoi(strchr(response, ' ') != NULL ? strchr(response, ' ') + 1 : "0");
    free(body);
    free(response);
    return (status >= 200 && status < 500) ? 0 : 1;
}

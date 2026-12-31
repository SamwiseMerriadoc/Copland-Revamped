/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_fetch.c — Power Patcher PROTOTYPE: on-demand download of the patch files and the
 * documentation from the project's public GitHub repository (owner, 2026-12-18).
 *
 * What one gp_fetch() call does:
 *   1. GET api.github.com/repos/<owner>/<repo>/commits/HEAD        -> the commit (default branch)
 *   2. GET api.github.com/repos/<owner>/<repo>/git/commits/<sha>   -> its date
 *   3. GET api.github.com/repos/<owner>/<repo>/git/trees/<sha>?recursive=1 -> every file + blob id
 *      Pinning: when the program was built with GP_PATCH_COMMIT (every release is), the patch
 *      files are listed and downloaded at that commit instead, and only the documentation comes
 *      from the newest one (the helpers beside the program compile in the SHA-256 of the patch
 *      files of their own commit).
 *   4. GET raw.githubusercontent.com/<owner>/<repo>/<sha>/<path>   for each file that is not in
 *      the cache yet (files are cached by git blob id and checked against it)
 *   5. write <cache>/snapshot (the files a build needs, repo-relative) and
 *      <cache>/Copland_Documentation_<commit12>.zip (documentation/ plus every other Markdown
 *      file; links that leave the ZIP are pointed at GitHub at the same commit, as
 *      make_docs_zip.sh does).
 * The only hosts ever contacted are the GitHub ones in ALLOWED_HOSTS, over TLS with the system's
 * certificate checks (the Mac OS X app: with the list of trusted certificates it carries, see
 * gp_bundle_ca_file()). The requests carry no cookies, no token and a fixed User-Agent.
 *
 * HTTP is spoken directly over GIO (GSocketClient + TLS from glib-networking, both already
 * present wherever GTK 4 is): no libcurl build dependency.
 */
#include "gp_fetch.h" /* and gp_core.h */

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define API_HOST "api.github.com"
#define RAW_HOST "raw.githubusercontent.com"
#define USER_AGENT "power-patcher"

static const char *const ALLOWED_HOSTS[] = {API_HOST, RAW_HOST, "github.com", "codeload.github.com",
                                            "objects.githubusercontent.com"};

typedef struct {
    gp_log_fn fn;
    gp_progress_fn prog;
    void *ud;
    GCancellable *cancel;
} ctx_t;

static void say(const ctx_t *c, const char *fmt, ...)
{
    char raw[4096], line[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(raw, sizeof raw, fmt, ap);
    va_end(ap);
    gp_redact(raw, line, sizeof line);
    if (c->fn)
        c->fn(c->ud, line);
}

static void progress(const ctx_t *c, double f, const char *what)
{
    if (c->prog)
        c->prog(c->ud, f, what);
}

/* ---------------------------------------------------------------------------- HTTP/1.1 over TLS */
typedef struct {
    GSocketClient *client;
    GIOStream *conn;
    char host[128];
    guint8 *buf;
    gsize len, pos, cap;
} http_t;

typedef struct {
    int status;
    GByteArray *body;
    char location[2048];
    int rate_remaining; /* x-ratelimit-remaining, -1 when absent */
    gboolean close, gzip;
} http_resp;

static void http_close(http_t *h)
{
    if (h->conn) {
        g_io_stream_close(h->conn, NULL, NULL);
        g_clear_object(&h->conn);
    }
    h->len = h->pos = 0;
    h->host[0] = 0;
}

static void http_free(http_t *h)
{
    http_close(h);
    g_clear_object(&h->client);
    g_free(h->buf);
    h->buf = NULL;
}

static gboolean h_fill(http_t *h, GCancellable *c, GError **e)
{
    gssize n;
    if (h->pos == h->len)
        h->pos = h->len = 0;
    if (h->len == h->cap) {
        if (h->pos > 0) {
            memmove(h->buf, h->buf + h->pos, h->len - h->pos);
            h->len -= h->pos;
            h->pos = 0;
        } else {
            h->cap = h->cap ? h->cap * 2 : 65536;
            h->buf = g_realloc(h->buf, h->cap);
        }
    }
    n = g_input_stream_read(g_io_stream_get_input_stream(h->conn), h->buf + h->len, h->cap - h->len, c, e);
    if (n < 0)
        return FALSE;
    if (n == 0) {
        g_set_error_literal(e, G_IO_ERROR, G_IO_ERROR_CONNECTION_CLOSED, "the server closed the connection");
        return FALSE;
    }
    h->len += (gsize)n;
    return TRUE;
}

/* One header or chunk-size line without its CRLF (g_malloc'd), NULL on error. */
static char *h_line(http_t *h, GCancellable *c, GError **e)
{
    for (;;) {
        guint8 *nl = h->len > h->pos ? memchr(h->buf + h->pos, '\n', h->len - h->pos) : NULL;
        if (nl) {
            gsize n = (gsize)(nl - (h->buf + h->pos));
            char *s = g_strndup((const char *)h->buf + h->pos, n);
            h->pos += n + 1;
            if (n > 0 && s[n - 1] == '\r')
                s[n - 1] = 0;
            return s;
        }
        if (h->len - h->pos > 65536) {
            g_set_error_literal(e, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "header line too long");
            return NULL;
        }
        if (!h_fill(h, c, e))
            return NULL;
    }
}

static gboolean h_take(http_t *h, gsize n, GByteArray *out, GCancellable *c, GError **e)
{
    while (n > 0) {
        gsize have = h->len - h->pos, k;
        if (have == 0) {
            if (!h_fill(h, c, e))
                return FALSE;
            continue;
        }
        k = have < n ? have : n;
        if (out)
            g_byte_array_append(out, h->buf + h->pos, (guint)k);
        h->pos += k;
        n -= k;
    }
    return TRUE;
}

static gboolean host_allowed(const char *host)
{
    gsize i;
    for (i = 0; i < G_N_ELEMENTS(ALLOWED_HOSTS); i++)
        if (g_ascii_strcasecmp(host, ALLOWED_HOSTS[i]) == 0)
            return TRUE;
    return FALSE;
}

static gboolean h_connect(http_t *h, const char *host, GCancellable *c, GError **e)
{
    GSocketConnection *sc;
    if (h->conn && strcmp(h->host, host) == 0)
        return TRUE;
    http_close(h);
    if (!h->client) {
        h->client = g_socket_client_new();
        g_socket_client_set_tls(h->client, TRUE);
        g_socket_client_set_timeout(h->client, 30);
    }
    sc = g_socket_client_connect_to_host(h->client, host, 443, c, e);
    if (!sc)
        return FALSE;
    h->conn = G_IO_STREAM(sc);
    g_strlcpy(h->host, host, sizeof h->host);
    return TRUE;
}

static void resp_clear(http_resp *r)
{
    if (r->body)
        g_byte_array_unref(r->body);
    memset(r, 0, sizeof *r);
}

/* One GET on the (possibly reused) connection. Returns FALSE with *e set on a transport error;
 * *stale is TRUE when a reused connection failed before any reply arrived (safe to retry). */
static gboolean h_get_once(http_t *h, const char *host, const char *path, const char *accept, gboolean want_gzip,
                           http_resp *r, gboolean *stale, GCancellable *c, GError **e)
{
    gboolean reused = h->conn && strcmp(h->host, host) == 0, chunked = FALSE;
    gint64 clen = -1;
    char *req, *line;
    gsize written;
    *stale = FALSE;
    if (!h_connect(h, host, c, e))
        return FALSE;
    req = g_strdup_printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: " USER_AGENT "\r\nAccept: %s\r\n"
                          "Accept-Encoding: %s\r\nConnection: keep-alive\r\n\r\n",
                          path, host, accept, want_gzip ? "gzip" : "identity");
    if (!g_output_stream_write_all(g_io_stream_get_output_stream(h->conn), req, strlen(req), &written, c, e)) {
        g_free(req);
        *stale = reused;
        http_close(h);
        return FALSE;
    }
    g_free(req);
    line = h_line(h, c, e);
    if (!line) {
        *stale = reused;
        http_close(h);
        return FALSE;
    }
    resp_clear(r);
    r->rate_remaining = -1;
    r->body = g_byte_array_new();
    if (strncmp(line, "HTTP/1.", 7) != 0 || strlen(line) < 12) {
        g_set_error(e, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "not an HTTP reply: %.40s", line);
        g_free(line);
        http_close(h);
        return FALSE;
    }
    r->status = atoi(line + 9);
    g_free(line);
    for (;;) {
        char *v;
        line = h_line(h, c, e);
        if (!line) {
            http_close(h);
            return FALSE;
        }
        if (!line[0]) {
            g_free(line);
            break;
        }
        v = strchr(line, ':');
        if (v) {
            *v++ = 0;
            while (*v == ' ' || *v == '\t')
                v++;
            if (g_ascii_strcasecmp(line, "content-length") == 0)
                clen = g_ascii_strtoll(v, NULL, 10);
            else if (g_ascii_strcasecmp(line, "transfer-encoding") == 0)
                chunked = g_ascii_strcasecmp(v, "chunked") == 0;
            else if (g_ascii_strcasecmp(line, "content-encoding") == 0)
                r->gzip = g_ascii_strcasecmp(v, "gzip") == 0;
            else if (g_ascii_strcasecmp(line, "location") == 0)
                g_strlcpy(r->location, v, sizeof r->location);
            else if (g_ascii_strcasecmp(line, "connection") == 0)
                r->close = g_ascii_strcasecmp(v, "close") == 0;
            else if (g_ascii_strcasecmp(line, "x-ratelimit-remaining") == 0)
                r->rate_remaining = atoi(v);
        }
        g_free(line);
    }
    if (r->status == 204 || r->status == 304 || (r->status >= 100 && r->status < 200)) {
        /* no body */
    } else if (chunked) {
        for (;;) {
            gsize n;
            line = h_line(h, c, e);
            if (!line) {
                http_close(h);
                return FALSE;
            }
            n = (gsize)g_ascii_strtoull(line, NULL, 16);
            g_free(line);
            if (n == 0)
                break;
            if (!h_take(h, n, r->body, c, e) || !h_take(h, 2, NULL, c, e)) {
                http_close(h);
                return FALSE;
            }
        }
        for (;;) { /* trailers */
            line = h_line(h, c, e);
            if (!line) {
                http_close(h);
                return FALSE;
            }
            if (!line[0]) {
                g_free(line);
                break;
            }
            g_free(line);
        }
    } else if (clen >= 0) {
        if (!h_take(h, (gsize)clen, r->body, c, e)) {
            http_close(h);
            return FALSE;
        }
    } else { /* until the server closes */
        GError *le = NULL;
        g_byte_array_append(r->body, h->buf + h->pos, (guint)(h->len - h->pos));
        h->pos = h->len = 0;
        while (h_fill(h, c, &le)) {
            g_byte_array_append(r->body, h->buf, (guint)h->len);
            h->pos = h->len = 0;
        }
        if (!g_error_matches(le, G_IO_ERROR, G_IO_ERROR_CONNECTION_CLOSED)) {
            g_propagate_error(e, le);
            http_close(h);
            return FALSE;
        }
        g_clear_error(&le);
        r->close = TRUE;
    }
    if (r->close)
        http_close(h);
    if (r->gzip && r->body->len > 0) {
        GZlibDecompressor *z = g_zlib_decompressor_new(G_ZLIB_COMPRESSOR_FORMAT_GZIP);
        GByteArray *plain = g_byte_array_new();
        guint8 tmp[65536];
        gsize in = 0;
        GConverterResult cr;
        do {
            gsize rd = 0, wr = 0;
            cr = g_converter_convert(G_CONVERTER(z), r->body->data + in, r->body->len - in, tmp, sizeof tmp,
                                     G_CONVERTER_INPUT_AT_END, &rd, &wr, e);
            if (cr == G_CONVERTER_ERROR) {
                g_object_unref(z);
                g_byte_array_unref(plain);
                return FALSE;
            }
            in += rd;
            g_byte_array_append(plain, tmp, (guint)wr);
        } while (cr != G_CONVERTER_FINISHED);
        g_object_unref(z);
        g_byte_array_unref(r->body);
        r->body = plain;
    }
    return TRUE;
}

/* GET https://host/path, following redirects that stay on GitHub's hosts. 0 on success (any HTTP
 * status), -1 on a transport error (logged). */
static int http_get(http_t *h, const ctx_t *c, const char *host0, const char *path0, const char *accept,
                    gboolean want_gzip, http_resp *r)
{
    char *host = g_strdup(host0), *path = g_strdup(path0);
    int hop, rc = -1;
    for (hop = 0; hop < 5; hop++) {
        GError *e = NULL;
        gboolean stale = FALSE, ok;
        if (!host_allowed(host)) {
            say(c, "ERROR: refusing to contact %s (not a GitHub host)", host);
            break;
        }
        ok = h_get_once(h, host, path, accept, want_gzip, r, &stale, c->cancel, &e);
        if (!ok && stale && !g_cancellable_is_cancelled(c->cancel)) { /* a kept-alive connection had gone away */
            g_clear_error(&e);
            ok = h_get_once(h, host, path, accept, want_gzip, r, &stale, c->cancel, &e);
        }
        if (!ok) {
            if (g_error_matches(e, G_IO_ERROR, G_IO_ERROR_CANCELLED))
                say(c, "Stopped.");
            else
                say(c, "ERROR: cannot reach %s: %s", host, e ? e->message : "unknown error");
            g_clear_error(&e);
            break;
        }
        if ((r->status == 301 || r->status == 302 || r->status == 307 || r->status == 308) && r->location[0]) {
            const char *u = r->location, *slash;
            if (!g_str_has_prefix(u, "https://")) {
                say(c, "ERROR: unexpected redirect to %s", u);
                break;
            }
            u += 8;
            slash = strchr(u, '/');
            g_free(host);
            g_free(path);
            host = slash ? g_strndup(u, (gsize)(slash - u)) : g_strdup(u);
            path = g_strdup(slash ? slash : "/");
            continue;
        }
        rc = 0;
        break;
    }
    if (hop == 5)
        say(c, "ERROR: too many redirects");
    g_free(host);
    g_free(path);
    return rc;
}

static int api_get(http_t *h, const ctx_t *c, const char *path, const char *accept, http_resp *r)
{
    if (http_get(h, c, API_HOST, path, accept, TRUE, r) != 0)
        return -1;
    if (r->status == 200)
        return 0;
    if ((r->status == 403 || r->status == 429) && r->rate_remaining == 0)
        say(c, "ERROR: GitHub's hourly limit for anonymous requests is used up on this network. "
               "Try again in an hour.");
    else if (r->status == 404)
        say(c, "ERROR: GitHub does not know %s/%s (HTTP 404)", GP_REPO_OWNER, GP_REPO_NAME);
    else
        say(c, "ERROR: GitHub answered HTTP %d for %s", r->status, path);
    return -1;
}

/* ------------------------------------------------------------------------------ the file list */
typedef struct {
    char *path;
    char sha[41];
    gsize size;
    int kind; /* bit 0: patch file (snapshot), bit 1: documentation (ZIP) */
} entry_t;

static void entry_clear(gpointer p) { g_free(((entry_t *)p)->path); }

static int kind_of(const char *p)
{
    int k = 0;
    /* the tracked build inputs of the patch step (goldenpatch, enduserpatch, mkcfmapp: C99 programs
     * beside this one, so no scripts are downloaded since 2026-12-19); config/notices/ (2026-12-26): the text
     * third_party_notices_install writes onto the disk */
    if (g_str_has_prefix(p, "config/pef/canonical/") || g_str_has_prefix(p, "config/pict/") ||
        g_str_has_prefix(p, "config/boot/") || g_str_has_prefix(p, "config/notices/"))
        k |= 1;
    if (g_str_has_prefix(p, "documentation/") || g_str_has_suffix(p, ".md"))
        k |= 2;
    return k;
}

/* A repo path is written below the cache: refuse anything that could leave it. */
static gboolean path_safe(const char *p)
{
    char **seg, **s;
    gboolean ok = TRUE;
    if (!p[0] || p[0] == '/' || strchr(p, '\\') || strlen(p) > 1000)
        return FALSE;
    seg = g_strsplit(p, "/", -1);
    for (s = seg; *s; s++)
        if (!(*s)[0] || strcmp(*s, ".") == 0 || strcmp(*s, "..") == 0)
            ok = FALSE;
    g_strfreev(seg);
    return ok;
}

/* Decode the JSON string that starts after the opening quote at *pp; leaves *pp after the closing
 * quote. Returns a g_malloc'd UTF-8 string or NULL. */
static char *json_string(const char **pp, const char *end)
{
    GString *s = g_string_new(NULL);
    const char *p = *pp;
    while (p < end && *p != '"') {
        if (*p != '\\') {
            g_string_append_c(s, *p++);
            continue;
        }
        if (++p >= end)
            break;
        switch (*p) {
        case 'n': g_string_append_c(s, '\n'); p++; break;
        case 't': g_string_append_c(s, '\t'); p++; break;
        case 'r': g_string_append_c(s, '\r'); p++; break;
        case 'b': g_string_append_c(s, '\b'); p++; break;
        case 'f': g_string_append_c(s, '\f'); p++; break;
        case 'u': {
            gunichar u = 0;
            int i;
            for (i = 1; i <= 4 && p + i < end; i++)
                u = u * 16 + (gunichar)g_ascii_xdigit_value(p[i]);
            p += 5;
            if (u >= 0xD800 && u < 0xDC00 && p + 5 < end && p[0] == '\\' && p[1] == 'u') {
                gunichar lo = 0;
                for (i = 2; i <= 5; i++)
                    lo = lo * 16 + (gunichar)g_ascii_xdigit_value(p[i]);
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                p += 6;
            }
            g_string_append_unichar(s, u);
            break;
        }
        default: g_string_append_c(s, *p++); break; /* \" \\ \/ */
        }
    }
    if (p >= end) {
        g_string_free(s, TRUE);
        return NULL;
    }
    *pp = p + 1;
    return g_string_free(s, FALSE);
}

/* Parse the git/trees reply into the entries this program wants. */
static GArray *parse_tree(const ctx_t *c, const char *js, gsize n)
{
    GArray *a = g_array_new(FALSE, TRUE, sizeof(entry_t));
    const char *end = js + n, *p = js;
    g_array_set_clear_func(a, entry_clear);
    if (g_strstr_len(js, (gssize)n, "\"truncated\":true")) {
        say(c, "ERROR: GitHub returned a shortened file list (the repository has grown too large for one request)");
        g_array_unref(a);
        return NULL;
    }
    while ((p = g_strstr_len(p, end - p, "{\"path\":\"")) != NULL) {
        const char *q = p + 9, *obj_end, *t;
        char *path = json_string(&q, end);
        gboolean in_str = FALSE;
        if (!path)
            break;
        for (obj_end = q; obj_end < end; obj_end++) { /* the object holds only strings and numbers */
            if (*obj_end == '\\' && in_str)
                obj_end++;
            else if (*obj_end == '"')
                in_str = !in_str;
            else if (*obj_end == '}' && !in_str)
                break;
        }
        if (obj_end < end && g_strstr_len(q, obj_end - q, "\"type\":\"blob\"") &&
            (t = g_strstr_len(q, obj_end - q, "\"sha\":\"")) != NULL && obj_end - t >= 7 + 41) {
            int k = kind_of(path);
            if (k && path_safe(path)) {
                entry_t e;
                const char *sz = g_strstr_len(q, obj_end - q, "\"size\":");
                memset(&e, 0, sizeof e);
                e.path = path;
                path = NULL;
                memcpy(e.sha, t + 7, 40);
                e.size = sz ? (gsize)g_ascii_strtoull(sz + 7, NULL, 10) : 0;
                e.kind = k;
                g_array_append_val(a, e);
            }
        }
        g_free(path);
        p = obj_end < end ? obj_end : end;
    }
    return a;
}

static gboolean hex40(const char *s)
{
    int i;
    for (i = 0; i < 40; i++)
        if (!g_ascii_isxdigit(s[i]))
            return FALSE;
    return TRUE;
}

static char *git_blob_sha1(const guint8 *p, gsize n)
{
    GChecksum *cs = g_checksum_new(G_CHECKSUM_SHA1);
    char hdr[32], *out;
    int k = g_snprintf(hdr, sizeof hdr, "blob %" G_GSIZE_FORMAT, n);
    g_checksum_update(cs, (const guchar *)hdr, k + 1); /* with the NUL */
    g_checksum_update(cs, p, (gssize)n);
    out = g_strdup(g_checksum_get_string(cs));
    g_checksum_free(cs);
    return out;
}

static gboolean write_atomic(const char *path, const guint8 *p, gsize n)
{
    return g_file_set_contents(path, (const char *)p, (gssize)n, NULL);
}

/* The file's bytes, from the blob cache or from GitHub (then cached). NULL on failure (logged). */
static GBytes *get_blob(http_t *h, const ctx_t *c, const char *commit, const entry_t *e, const char *blobdir,
                        int *downloaded)
{
    char *bp = g_build_filename(blobdir, e->sha, NULL), *data = NULL, *sha, *esc, *url;
    gsize len = 0;
    http_resp r = {0};
    GBytes *out = NULL;
    if (g_file_get_contents(bp, &data, &len, NULL)) {
        sha = git_blob_sha1((const guint8 *)data, len);
        if (strcmp(sha, e->sha) == 0) {
            g_free(sha);
            g_free(bp);
            return g_bytes_new_take(data, len);
        }
        g_free(sha);
        g_free(data); /* damaged cache entry: fetch it again */
    }
    esc = g_uri_escape_string(e->path, "/", FALSE);
    url = g_strdup_printf("/%s/%s/%s/%s", GP_REPO_OWNER, GP_REPO_NAME, commit, esc);
    g_free(esc);
    if (http_get(h, c, RAW_HOST, url, "*/*", FALSE, &r) == 0) {
        if (r.status != 200) {
            say(c, "ERROR: GitHub answered HTTP %d for %s", r.status, e->path);
        } else {
            sha = git_blob_sha1(r.body->data, r.body->len);
            if (strcmp(sha, e->sha) != 0) {
                say(c, "ERROR: %s arrived damaged (git id %s, expected %s)", e->path, sha, e->sha);
            } else if (!write_atomic(bp, r.body->data, r.body->len)) {
                say(c, "ERROR: cannot write to the cache folder");
            } else {
                out = g_bytes_new(r.body->data, r.body->len);
                (*downloaded)++;
            }
            g_free(sha);
        }
    }
    resp_clear(&r);
    g_free(url);
    g_free(bp);
    return out;
}

/* ------------------------------------------------------------------------------------ ZIP writer */
static guint32 crc32_of(const guint8 *p, gsize n)
{
    static guint32 tab[256];
    guint32 c = 0xFFFFFFFFu;
    gsize i;
    if (!tab[1]) {
        guint32 k, j;
        for (k = 0; k < 256; k++) {
            guint32 v = k;
            for (j = 0; j < 8; j++)
                v = (v & 1) ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            tab[k] = v;
        }
    }
    for (i = 0; i < n; i++)
        c = tab[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void le16(GByteArray *a, guint v)
{
    guint8 b[2] = {(guint8)v, (guint8)(v >> 8)};
    g_byte_array_append(a, b, 2);
}
static void le32(GByteArray *a, guint32 v)
{
    guint8 b[4] = {(guint8)v, (guint8)(v >> 8), (guint8)(v >> 16), (guint8)(v >> 24)};
    g_byte_array_append(a, b, 4);
}

typedef struct {
    GByteArray *file, *central;
    guint count, dos_time, dos_date;
} zip_t;

static void zip_add(zip_t *z, const char *name, const guint8 *p, gsize n)
{
    GZlibCompressor *zc = g_zlib_compressor_new(G_ZLIB_COMPRESSOR_FORMAT_RAW, 9);
    GByteArray *def = g_byte_array_new();
    guint8 tmp[65536];
    gsize in = 0;
    GConverterResult cr = G_CONVERTER_FINISHED;
    guint32 crc = crc32_of(p, n), off = z->file->len;
    guint method = 8, namelen = (guint)strlen(name);
    const guint8 *body;
    gsize blen;
    if (n > 0) {
        do {
            gsize rd = 0, wr = 0;
            cr = g_converter_convert(G_CONVERTER(zc), p + in, n - in, tmp, sizeof tmp, G_CONVERTER_INPUT_AT_END, &rd,
                                     &wr, NULL);
            if (cr == G_CONVERTER_ERROR)
                break;
            in += rd;
            g_byte_array_append(def, tmp, (guint)wr);
        } while (cr != G_CONVERTER_FINISHED);
    }
    g_object_unref(zc);
    if (n == 0 || cr == G_CONVERTER_ERROR || def->len >= n) { /* store */
        method = 0;
        body = p;
        blen = n;
    } else {
        body = def->data;
        blen = def->len;
    }
    le32(z->file, 0x04034b50);
    le16(z->file, 20);
    le16(z->file, 0x0800); /* names are UTF-8 */
    le16(z->file, method);
    le16(z->file, z->dos_time);
    le16(z->file, z->dos_date);
    le32(z->file, crc);
    le32(z->file, (guint32)blen);
    le32(z->file, (guint32)n);
    le16(z->file, namelen);
    le16(z->file, 0);
    g_byte_array_append(z->file, (const guint8 *)name, namelen);
    if (blen)
        g_byte_array_append(z->file, body, (guint)blen);

    le32(z->central, 0x02014b50);
    le16(z->central, (3 << 8) | 20);
    le16(z->central, 20);
    le16(z->central, 0x0800);
    le16(z->central, method);
    le16(z->central, z->dos_time);
    le16(z->central, z->dos_date);
    le32(z->central, crc);
    le32(z->central, (guint32)blen);
    le32(z->central, (guint32)n);
    le16(z->central, namelen);
    le16(z->central, 0);
    le16(z->central, 0);
    le16(z->central, 0);
    le16(z->central, 0);
    le32(z->central, 0100644u << 16);
    le32(z->central, off);
    g_byte_array_append(z->central, (const guint8 *)name, namelen);
    z->count++;
    g_byte_array_unref(def);
}

static gboolean zip_finish(zip_t *z, const char *path)
{
    guint32 cd_off = z->file->len, cd_len = z->central->len;
    g_byte_array_append(z->file, z->central->data, z->central->len);
    le32(z->file, 0x06054b50);
    le16(z->file, 0);
    le16(z->file, 0);
    le16(z->file, z->count);
    le16(z->file, z->count);
    le32(z->file, cd_len);
    le32(z->file, cd_off);
    le16(z->file, 0);
    return write_atomic(path, z->file->data, z->file->len);
}

/* ------------------------------------------------------- documentation links that leave the ZIP */
/* "a/b/../c/./d" -> "a/c/d"; NULL when the path climbs above the repository root. */
static char *norm_path(const char *p)
{
    char **seg = g_strsplit(p, "/", -1), **s;
    GPtrArray *keep = g_ptr_array_new();
    char *out = NULL;
    gboolean ok = TRUE;
    for (s = seg; *s && ok; s++) {
        if (!(*s)[0] || strcmp(*s, ".") == 0)
            continue;
        if (strcmp(*s, "..") == 0) {
            if (keep->len == 0)
                ok = FALSE;
            else
                g_ptr_array_remove_index(keep, keep->len - 1);
        } else {
            g_ptr_array_add(keep, *s);
        }
    }
    if (ok && keep->len > 0) {
        g_ptr_array_add(keep, NULL);
        out = g_strjoinv("/", (char **)keep->pdata);
    }
    g_ptr_array_free(keep, TRUE);
    g_strfreev(seg);
    return out;
}

static gboolean in_zip(const GArray *docs, GHashTable *have, const char *p)
{
    char *pre;
    gboolean hit = FALSE;
    guint i;
    if (g_hash_table_contains(have, p))
        return TRUE;
    pre = g_strconcat(p, "/", NULL);
    for (i = 0; i < docs->len && !hit; i++)
        hit = g_str_has_prefix(g_array_index(docs, entry_t *, i)->path, pre);
    g_free(pre);
    return hit;
}

static gboolean has_scheme(const char *t)
{
    const char *p = t;
    while (*p >= 'a' && *p <= 'z')
        p++;
    return p > t && *p == ':';
}

/* The same rule as make_docs_zip.sh: every "](target)" whose target is a relative path to a file
 * that is not in the ZIP becomes a GitHub link at this commit. Returns the new text. */
static GString *rewrite_links(const char *md_path, const char *text, gsize n, const char *base, const GArray *docs,
                              GHashTable *have, int *count)
{
    GString *out = g_string_sized_new(n + 256);
    char *dir = g_path_get_dirname(md_path);
    const char *p = text, *end = text + n;
    if (strcmp(dir, ".") == 0)
        dir[0] = 0;
    while (p < end) {
        const char *nl = memchr(p, '\n', (gsize)(end - p)), *le = nl ? nl : end, *q = p;
        while (q < le) {
            const char *m = g_strstr_len(q, le - q, "]("), *close;
            char *tgt, *anchor, *full, *np;
            if (!m)
                break;
            close = memchr(m + 2, ')', (gsize)(le - (m + 2)));
            if (!close)
                break;
            if (close == m + 2) { /* "]()" does not match the pattern */
                g_string_append_len(out, q, m + 2 - q);
                q = m + 2;
                continue;
            }
            g_string_append_len(out, q, m - q);
            tgt = g_strndup(m + 2, (gsize)(close - (m + 2)));
            anchor = strchr(tgt, '#');
            if (anchor) {
                char *a = g_strdup(anchor);
                *anchor = 0;
                anchor = a;
            }
            np = NULL;
            if (tgt[0] && !has_scheme(tgt)) {
                full = dir[0] ? g_strconcat(dir, "/", tgt, NULL) : g_strdup(tgt);
                np = norm_path(full);
                g_free(full);
            }
            if (np && !in_zip(docs, have, np)) {
                g_string_append_printf(out, "](%s/%s%s)", base, np, anchor ? anchor : "");
                (*count)++;
            } else {
                g_string_append_len(out, m, close + 1 - m);
            }
            g_free(np);
            g_free(anchor);
            g_free(tgt);
            q = close + 1;
        }
        g_string_append_len(out, q, le - q);
        if (nl)
            g_string_append_c(out, '\n');
        p = nl ? nl + 1 : end;
    }
    g_free(dir);
    return out;
}

const char gp_pin_marker[] = "GP_PATCH_COMMIT=" GP_PATCH_COMMIT;

/* --------------------------------------------------------------------------------- cache layout */
char *gp_default_cache_dir(void) { return g_build_filename(g_get_user_cache_dir(), "power-patcher", NULL); }

static void rm_rf(const char *path)
{
    GDir *d;
    const char *n;
    if (!g_file_test(path, G_FILE_TEST_IS_DIR) || g_file_test(path, G_FILE_TEST_IS_SYMLINK)) {
        g_remove(path);
        return;
    }
    d = g_dir_open(path, 0, NULL);
    if (d) {
        while ((n = g_dir_read_name(d)) != NULL) {
            char *c = g_build_filename(path, n, NULL);
            rm_rf(c);
            g_free(c);
        }
        g_dir_close(d);
    }
    g_rmdir(path);
}

static int cmp_entry_ptr(gconstpointer a, gconstpointer b)
{
    return strcmp((*(entry_t *const *)a)->path, (*(entry_t *const *)b)->path);
}

static char *state_path(const char *cache) { return g_build_filename(cache, "snapshot.state", NULL); }

/* The commit's day in the user's own time zone (the stored date is UTC, which is already the next
 * day for an evening commit west of Greenwich). Falls back to the stored day. */
void gp_snapshot_local_day(const gp_snapshot *s, char *out, size_t outn)
{
    GDateTime *utc = g_date_time_new_from_iso8601(s->commit_date, NULL), *loc = utc ? g_date_time_to_local(utc) : NULL;
    if (loc)
        g_snprintf(out, outn, "%04d-%02d-%02d", g_date_time_get_year(loc), g_date_time_get_month(loc),
                   g_date_time_get_day_of_month(loc));
    else
        g_snprintf(out, outn, "%.10s", s->commit_date);
    if (loc)
        g_date_time_unref(loc);
    if (utc)
        g_date_time_unref(utc);
}

int gp_snapshot_load(const char *cache_dir, gp_snapshot *out)
{
    char *sp = state_path(cache_dir), *txt = NULL, **lines, **l, *zip = NULL, *snap;
    gp_snapshot s;
    int ok;
    memset(&s, 0, sizeof s);
    if (!g_file_get_contents(sp, &txt, NULL, NULL)) {
        g_free(sp);
        return -1;
    }
    g_free(sp);
    lines = g_strsplit(txt, "\n", -1);
    g_free(txt);
    for (l = lines; *l; l++) {
        char *v = strchr(*l, '=');
        if (!v)
            continue;
        *v++ = 0;
        if (strcmp(*l, "commit") == 0)
            g_strlcpy(s.commit, v, sizeof s.commit);
        else if (strcmp(*l, "patch_commit") == 0)
            g_strlcpy(s.patch_commit, v, sizeof s.patch_commit);
        else if (strcmp(*l, "commit_date") == 0)
            g_strlcpy(s.commit_date, v, sizeof s.commit_date);
        else if (strcmp(*l, "fetched") == 0)
            g_strlcpy(s.fetched, v, sizeof s.fetched);
        else if (strcmp(*l, "patch_files") == 0)
            s.patch_files = atoi(v);
        else if (strcmp(*l, "doc_files") == 0)
            s.doc_files = atoi(v);
        else if (strcmp(*l, "links_rewritten") == 0)
            s.links_rewritten = atoi(v);
        else if (strcmp(*l, "docs_zip") == 0 && !strchr(v, '/'))
            zip = g_build_filename(cache_dir, v, NULL);
    }
    g_strfreev(lines);
    snap = g_build_filename(cache_dir, "snapshot", NULL);
    g_strlcpy(s.snapshot, snap, sizeof s.snapshot);
    if (zip)
        g_strlcpy(s.docs_zip, zip, sizeof s.docs_zip);
    if (!s.patch_commit[0]) /* a cache written before 0.3 took everything from the one commit */
        g_strlcpy(s.patch_commit, s.commit, sizeof s.patch_commit);
    ok = hex40(s.commit) && strlen(s.commit) == 40 && hex40(s.patch_commit) && strlen(s.patch_commit) == 40 && g_file_test(snap, G_FILE_TEST_IS_DIR) && zip &&
         g_file_test(zip, G_FILE_TEST_IS_REGULAR);
    g_free(snap);
    g_free(zip);
    if (!ok)
        return -1;
    if (GP_PATCH_COMMIT[0] && strcmp(s.patch_commit, GP_PATCH_COMMIT) != 0)
        return -1; /* patch files of another commit than this release's: fetch again */
    if (out)
        *out = s;
    return 0;
}

/* ---------------------------------------------------------------------------------------- fetch */
int gp_fetch(const char *cache_dir, gp_log_fn fn, gp_progress_fn prog, void *ud, void *cancel, gp_snapshot *out)
{
    ctx_t c = {fn, prog, ud, cancel ? G_CANCELLABLE(cancel) : NULL};
    http_t h = {0};
    http_resp r = {0};
    gp_snapshot s;
    GArray *entries = NULL, *pentries = NULL, *docs = NULL;
    GHashTable *have = NULL;
    char *blobdir = NULL, *snap_new = NULL, *snap = NULL, *zip_path = NULL, *zip_name = NULL, *api = NULL,
         *base = NULL, *top = NULL;
    const char *d;
    zip_t z = {0};
    guint i, total, nth = 0;
    int rc = -1, year, mon, day, hh, mm, ss, pinned = 0;

    memset(&s, 0, sizeof s);
    if (GP_PATCH_COMMIT[0]) {
        if (strlen(GP_PATCH_COMMIT) != 40 || !hex40(GP_PATCH_COMMIT)) {
            say(&c, "ERROR: this program was built with a malformed release commit \"%s\" (it must be 40 hex digits)",
                GP_PATCH_COMMIT);
            return -1;
        }
        pinned = 1;
    }
    if (!g_tls_backend_supports_tls(g_tls_backend_get_default())) {
        say(&c, "ERROR: this system has no TLS support for GLib (install the glib-networking package)");
        return -1;
    }
    if (gp_bundle_ca_file()) {
        GError *e = NULL;
        GTlsDatabase *db = g_tls_file_database_new(gp_bundle_ca_file(), &e);
        if (!db) {
            say(&c, "ERROR: the program's list of trusted certificates cannot be read: %s", e->message);
            g_error_free(e);
            return -1;
        }
        g_tls_backend_set_default_database(g_tls_backend_get_default(), db);
        g_object_unref(db);
    }
    blobdir = g_build_filename(cache_dir, "blobs", NULL);
    if (g_mkdir_with_parents(blobdir, 0700) != 0) {
        say(&c, "ERROR: cannot create the cache folder %s", cache_dir);
        goto done;
    }

    say(&c, "Connecting to github.com/%s/%s", GP_REPO_OWNER, GP_REPO_NAME);
    progress(&c, 0.0, "Connecting to GitHub");
    api = g_strdup_printf("/repos/%s/%s/commits/HEAD", GP_REPO_OWNER, GP_REPO_NAME);
    if (api_get(&h, &c, api, "application/vnd.github.sha", &r) != 0)
        goto done;
    if (r.body->len < 40 || !hex40((const char *)r.body->data)) {
        say(&c, "ERROR: unexpected reply for the current commit");
        goto done;
    }
    memcpy(s.commit, r.body->data, 40);
    g_free(api);
    api = g_strdup_printf("/repos/%s/%s/git/commits/%s", GP_REPO_OWNER, GP_REPO_NAME, s.commit);
    if (api_get(&h, &c, api, "application/vnd.github+json", &r) != 0)
        goto done;
    g_byte_array_append(r.body, (const guint8 *)"", 1);
    d = strstr((const char *)r.body->data, "\"committer\"");
    d = d ? strstr(d, "\"date\":\"") : NULL;
    if (!d || sscanf(d + 8, "%4d-%2d-%2dT%2d:%2d:%2d", &year, &mon, &day, &hh, &mm, &ss) != 6) {
        say(&c, "ERROR: unexpected reply for the commit's date");
        goto done;
    }
    g_snprintf(s.commit_date, sizeof s.commit_date, "%04d-%02d-%02dT%02d:%02d:%02dZ", year, mon, day, hh, mm, ss);
    {
        char day_local[16];
        gp_snapshot_local_day(&s, day_local, sizeof day_local);
        say(&c, "  documentation: commit %.12s of %s", s.commit, day_local);
    }

    if (pinned) {
        memcpy(s.patch_commit, GP_PATCH_COMMIT, 41);
        say(&c, "  patch files: commit %.12s (the commit this release was built from)", s.patch_commit);
    } else {
        memcpy(s.patch_commit, s.commit, 41);
        say(&c, "  this build is not pinned to a release commit: the patch files come from commit %.12s, "
                "the newest one", s.patch_commit);
    }

    progress(&c, 0.02, "Reading the file list");
    g_free(api);
    api = g_strdup_printf("/repos/%s/%s/git/trees/%s?recursive=1", GP_REPO_OWNER, GP_REPO_NAME, s.commit);
    if (api_get(&h, &c, api, "application/vnd.github+json", &r) != 0)
        goto done;
    entries = parse_tree(&c, (const char *)r.body->data, r.body->len);
    resp_clear(&r);
    if (!entries)
        goto done;
    if (strcmp(s.patch_commit, s.commit) == 0) {
        pentries = g_array_ref(entries); /* one commit: one tree */
    } else {
        g_free(api);
        api = g_strdup_printf("/repos/%s/%s/git/trees/%s?recursive=1", GP_REPO_OWNER, GP_REPO_NAME, s.patch_commit);
        if (api_get(&h, &c, api, "application/vnd.github+json", &r) != 0) {
            say(&c, "ERROR: the release commit %.12s cannot be read from GitHub", s.patch_commit);
            goto done;
        }
        pentries = parse_tree(&c, (const char *)r.body->data, r.body->len);
        resp_clear(&r);
        if (!pentries)
            goto done;
    }
    docs = g_array_new(FALSE, FALSE, sizeof(entry_t *));
    have = g_hash_table_new(g_str_hash, g_str_equal);
    for (i = 0; i < pentries->len; i++)
        if (g_array_index(pentries, entry_t, i).kind & 1)
            s.patch_files++;
    for (i = 0; i < entries->len; i++) {
        entry_t *e = &g_array_index(entries, entry_t, i);
        if (e->kind & 2) {
            g_array_append_val(docs, e);
            g_hash_table_add(have, e->path);
        }
    }
    g_array_sort(docs, cmp_entry_ptr);
    s.doc_files = (int)docs->len;
    if (s.patch_files == 0 || s.doc_files == 0) {
        say(&c, "ERROR: the repository does not hold the expected patch files and documentation");
        goto done;
    }
    say(&c, "  %d patch files, %d documentation files", s.patch_files, s.doc_files);

    /* the snapshot is assembled beside the old one and swapped in only when everything arrived */
    snap_new = g_build_filename(cache_dir, "snapshot.new", NULL);
    snap = g_build_filename(cache_dir, "snapshot", NULL);
    rm_rf(snap_new);
    top = g_strdup_printf("Copland_Documentation_%.12s", s.commit);
    zip_name = g_strconcat(top, ".zip", NULL);
    zip_path = g_build_filename(cache_dir, zip_name, NULL);
    base = g_strdup_printf("https://github.com/%s/%s/blob/%s", GP_REPO_OWNER, GP_REPO_NAME, s.commit);
    z.file = g_byte_array_new();
    z.central = g_byte_array_new();
    z.dos_date = (guint)(((year - 1980) << 9) | (mon << 5) | day);
    z.dos_time = (guint)((hh << 11) | (mm << 5) | (ss / 2));

    total = (guint)(s.patch_files + s.doc_files);
    for (i = 0; i < pentries->len; i++) { /* patch files first, in list order, from the patch commit */
        entry_t *e = &g_array_index(pentries, entry_t, i);
        GBytes *b;
        gsize n;
        const guint8 *p;
        if (!(e->kind & 1))
            continue;
        if (g_cancellable_is_cancelled(c.cancel)) {
            say(&c, "Stopped.");
            goto done;
        }
        progress(&c, 0.05 + 0.9 * nth++ / total, e->path);
        b = get_blob(&h, &c, s.patch_commit, e, blobdir, &s.downloaded);
        if (!b)
            goto done;
        p = g_bytes_get_data(b, &n);
        {
            char *dst = g_build_filename(snap_new, e->path, NULL), *dir = g_path_get_dirname(dst);
            gboolean ok = g_mkdir_with_parents(dir, 0700) == 0 && write_atomic(dst, p, n);
            g_free(dir);
            g_free(dst);
            if (!ok) {
                say(&c, "ERROR: cannot write to the cache folder");
                g_bytes_unref(b);
                goto done;
            }
        }
        g_bytes_unref(b);
    }
    progress(&c, 0.05 + 0.9 * nth / total, "Packing the documentation");
    for (i = 0; i < docs->len; i++) { /* the ZIP, in path order (every blob is cached by now) */
        entry_t *e = g_array_index(docs, entry_t *, i);
        char *name = g_strconcat(top, "/", e->path, NULL);
        GBytes *b;
        gsize n;
        const guint8 *p;
        if (g_cancellable_is_cancelled(c.cancel)) {
            say(&c, "Stopped.");
            g_free(name);
            goto done;
        }
        progress(&c, 0.05 + 0.9 * nth++ / total, e->path);
        b = get_blob(&h, &c, s.commit, e, blobdir, &s.downloaded);
        if (!b) {
            g_free(name);
            goto done;
        }
        p = g_bytes_get_data(b, &n);
        if (g_str_has_suffix(e->path, ".md")) {
            GString *t = rewrite_links(e->path, (const char *)p, n, base, docs, have, &s.links_rewritten);
            zip_add(&z, name, (const guint8 *)t->str, t->len);
            g_string_free(t, TRUE);
        } else {
            zip_add(&z, name, p, n);
        }
        g_bytes_unref(b);
        g_free(name);
    }
    {
        char *name = g_strconcat(top, "/ZIP_VERSION.txt", NULL);
        char *txt = g_strdup_printf("Copland OS reconstruction project documentation\ncommit %s\n"
                                    "links outside this ZIP point to %s\n", s.commit, base);
        zip_add(&z, name, (const guint8 *)txt, strlen(txt));
        g_free(txt);
        g_free(name);
    }
    if (!zip_finish(&z, zip_path)) {
        say(&c, "ERROR: cannot write the documentation ZIP");
        goto done;
    }
    rm_rf(snap);
    if (g_rename(snap_new, snap) != 0) {
        say(&c, "ERROR: cannot put the new patch files in place");
        goto done;
    }
    {
        GDateTime *now = g_date_time_new_now_local();
        char *sp = state_path(cache_dir), *txt, *stamp = now ? g_date_time_format(now, "%Y-%m-%d %H:%M") : NULL;
        GDir *dd = g_dir_open(cache_dir, 0, NULL);
        const char *n;
        g_strlcpy(s.fetched, stamp ? stamp : "", sizeof s.fetched);
        g_free(stamp);
        if (now)
            g_date_time_unref(now);
        txt = g_strdup_printf("commit=%s\npatch_commit=%s\ncommit_date=%s\nfetched=%s\npatch_files=%d\n"
                              "doc_files=%d\nlinks_rewritten=%d\ndocs_zip=%s\n",
                              s.commit, s.patch_commit, s.commit_date, s.fetched, s.patch_files, s.doc_files, s.links_rewritten,
                              zip_name);
        if (!write_atomic(sp, (const guint8 *)txt, strlen(txt))) {
            say(&c, "ERROR: cannot write to the cache folder");
            g_free(txt);
            g_free(sp);
            if (dd)
                g_dir_close(dd);
            goto done;
        }
        g_free(txt);
        g_free(sp);
        while (dd && (n = g_dir_read_name(dd)) != NULL) /* older documentation ZIPs are replaced */
            if (g_str_has_prefix(n, "Copland_Documentation_") && g_str_has_suffix(n, ".zip") &&
                strcmp(n, zip_name) != 0) {
                char *old = g_build_filename(cache_dir, n, NULL);
                g_remove(old);
                g_free(old);
            }
        if (dd)
            g_dir_close(dd);
    }
    g_strlcpy(s.snapshot, snap, sizeof s.snapshot);
    g_strlcpy(s.docs_zip, zip_path, sizeof s.docs_zip);
    progress(&c, 1.0, "Done");
    say(&c, "  downloaded %d file%s; %d were already here", s.downloaded, s.downloaded == 1 ? "" : "s",
        (int)total - s.downloaded);
    say(&c, "  documentation: %s (%d files, %d links pointed at GitHub)", zip_name, s.doc_files, s.links_rewritten);
    say(&c, "Patch files are up to date.");
    if (out)
        *out = s;
    rc = 0;

done:
    if (rc != 0 && snap_new)
        rm_rf(snap_new);
    resp_clear(&r);
    http_free(&h);
    if (z.file)
        g_byte_array_unref(z.file);
    if (z.central)
        g_byte_array_unref(z.central);
    if (have)
        g_hash_table_destroy(have);
    if (docs)
        g_array_unref(docs);
    if (entries)
        g_array_unref(entries);
    if (pentries)
        g_array_unref(pentries);
    g_free(blobdir);
    g_free(snap_new);
    g_free(snap);
    g_free(zip_path);
    g_free(zip_name);
    g_free(api);
    g_free(base);
    g_free(top);
    return rc;
}

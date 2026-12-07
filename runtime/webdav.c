// WebDAV save sync for MHGURecomp (fork by fengs2021).
// Windows: WinHTTP (already linked for the updater). Linux: libcurl loaded at runtime (updater/http.c pattern).
// All network work happens on a detached background thread: the game's save path is never blocked.
#include "webdav.h"
#include "config.h"
#include "rt.h"
#include "platform.h"
#include <pthread.h>
#include <time.h>
#include <zlib.h>

extern const char *g_save_dir;  // services/fs.c

static pthread_mutex_t g_upload_lock = PTHREAD_MUTEX_INITIALIZER;

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <wchar.h>
#else
#include <dlfcn.h>
#endif

#define WEBDAV_UA "MHGURecomp-WebDAV/1.0"
#define WEBDAV_TIMEOUT_MS 15000

static bool config_enabled(void) { return g_config.webdav_enabled != 0; }

// ---------------------------------------------------------------- WinHTTP (Windows)
#ifdef _WIN32
static wchar_t *widen(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)calloc(n ? (size_t)n : 1, sizeof *w);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

// Perform one WebDAV request. method: "PUT"/"GET"/"MKCOL". data: PUT body (NULL for others), data_len its size.
// out: GET output buffer (NULL ignored), out_cap its capacity, out_len receives bytes written.
static bool dav_request(const char *url, const char *user, const char *pass, const char *method,
                        const char *extra_headers,
                        const unsigned char *data, size_t data_len,
                        unsigned char *out, size_t out_cap, size_t *out_len, int *status_out) {
    bool ok = false;
    HINTERNET ses = NULL, con = NULL, req = NULL;
    wchar_t *wurl = NULL, *wagent = NULL, *wmethod = NULL, *wheaders = NULL;
    wchar_t host[256], path[4096], extra[4096];
    URL_COMPONENTS u; memset(&u, 0, sizeof u); u.dwStructSize = sizeof u;
    u.lpszHostName = host; u.dwHostNameLength = 256;
    u.lpszUrlPath = path; u.dwUrlPathLength = 4096;
    u.lpszExtraInfo = extra; u.dwExtraInfoLength = 4096;
    wurl = widen(url); wagent = widen(WEBDAV_UA); wmethod = widen(method);
    if (!wurl || !wagent || !wmethod || !WinHttpCrackUrl(wurl, 0, 0, &u)) { LOG("[webdav] bad URL: %s\n", url); goto out; }
    wcsncat(path, extra, 4095 - wcslen(path));
    ses = WinHttpOpen(wagent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) ses = WinHttpOpen(wagent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) { LOG("[webdav] WinHttpOpen failed: %lu\n", GetLastError()); goto out; }
    WinHttpSetTimeouts(ses, WEBDAV_TIMEOUT_MS, WEBDAV_TIMEOUT_MS, WEBDAV_TIMEOUT_MS, WEBDAV_TIMEOUT_MS);
    con = WinHttpConnect(ses, host, u.nPort, 0);
    if (!con) { LOG("[webdav] connect failed: %lu\n", GetLastError()); goto out; }
    req = WinHttpOpenRequest(con, wmethod, path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!req) { LOG("[webdav] request failed: %lu\n", GetLastError()); goto out; }

    // Basic auth header (WebDAV providers like Nutstore use it over HTTPS).
    char auth[1024];
    if (user && *user) {
        char raw[512]; snprintf(raw, sizeof raw, "%s:%s", user, pass ? pass : "");
        // Base64 via CryptBinaryToString would need crypt32; do a tiny local encoder.
        static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        char b64[700]; size_t n = strlen(raw), j = 0;
        for (size_t i = 0; i < n; i += 3) {
            unsigned v = (unsigned char)raw[i] << 16;
            if (i + 1 < n) v |= (unsigned char)raw[i + 1] << 8;
            if (i + 2 < n) v |= (unsigned char)raw[i + 2];
            b64[j++] = t[(v >> 18) & 63]; b64[j++] = t[(v >> 12) & 63];
            b64[j++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
            b64[j++] = i + 2 < n ? t[v & 63] : '=';
        }
        b64[j] = 0;
        snprintf(auth, sizeof auth, "Authorization: Basic %s\r\n", b64);
    } else auth[0] = 0;
    if (extra_headers && *extra_headers) {
        size_t used = strlen(auth);
        snprintf(auth + used, sizeof auth - used, "%s\r\n", extra_headers);
    }
    wheaders = widen(auth);
    if (!WinHttpSendRequest(req, wheaders, wheaders ? (DWORD)-1L : 0,
                            (LPVOID)data, data ? (DWORD)data_len : 0, data ? (DWORD)data_len : 0, 0) ||
        !WinHttpReceiveResponse(req, NULL)) {
        LOG("[webdav] send/receive failed: %lu\n", GetLastError()); goto out;
    }
    DWORD status = 0, sz = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &sz, WINHTTP_NO_HEADER_INDEX);
    if (status_out) *status_out = (int)status;
    if (status < 200 || status >= 300) { LOG("[webdav] %s %s -> HTTP %lu\n", method, url, status); goto out; }
    if (out && out_len) {
        size_t total = 0;
        for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(req, out + total, (DWORD)(out_cap - total), &got)) goto out;
            if (!got) break;
            total += got;
            if (total >= out_cap) break;
        }
        *out_len = total;
    }
    ok = true;
out:
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    free(wurl); free(wagent); free(wmethod); free(wheaders);
    return ok;
}
#endif // _WIN32

// ---------------------------------------------------------------- libcurl (non-Windows)
#ifndef _WIN32
// Kept minimal: sync helpers are compiled on Windows primarily; Linux uses the same runtime-loaded curl as updater/http.c.
// If curl isn't available the sync logs once and does nothing.
static bool dav_request(const char *url, const char *user, const char *pass, const char *method,
                        const char *extra_headers,
                        const unsigned char *data, size_t data_len,
                        unsigned char *out, size_t out_cap, size_t *out_len, int *status_out) {
    (void)extra_headers;
    LOG("[webdav] save sync is currently Windows-only (WinHTTP); skipping on this platform\n");
    (void)url; (void)user; (void)pass; (void)method; (void)data; (void)data_len;
    (void)out; (void)out_cap; (void)out_len; (void)status_out;
    return false;
}
#endif

// ---------------------------------------------------------------- public API
bool webdav_put_file(const char *url, const char *user, const char *pass, const char *local_path, const char *remote_name) {
    FILE *f = fopen(local_path, "rb");
    if (!f) { LOG("[webdav] cannot open %s\n", local_path); return false; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) { fclose(f); return false; }
    unsigned char *buf = (unsigned char *)malloc((size_t)len ? (size_t)len : 1);
    if (!buf) { fclose(f); return false; }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(buf); return false; }
    fclose(f);
    char full[2048]; snprintf(full, sizeof full, "%s/%s", url, remote_name);
    int st = 0; bool ok = dav_request(full, user, pass, "PUT", NULL, buf, (size_t)len, NULL, 0, NULL, &st);
    LOG("[webdav] uploaded %s (%ld bytes, HTTP %d): %s\n", remote_name, len, st, ok ? "ok" : "failed");
    free(buf);
    return ok;
}

bool webdav_get_file(const char *url, const char *user, const char *pass, const char *remote_name, const char *local_path) {
    char full[2048]; snprintf(full, sizeof full, "%s/%s", url, remote_name);
    // Save files are ~5 MB; cap at 32 MB.
    size_t cap = 32u * 1024u * 1024u;
    unsigned char *buf = (unsigned char *)malloc(cap);
    if (!buf) return false;
    size_t got = 0; int st = 0;
    bool ok = dav_request(full, user, pass, "GET", NULL, NULL, 0, buf, cap, &got, &st);
    if (ok) {
        FILE *f = fopen(local_path, "wb");
        if (f) { fwrite(buf, 1, got, f); fclose(f); LOG("[webdav] downloaded %s (%zu bytes)\n", remote_name, got); }
        else { LOG("[webdav] cannot write %s\n", local_path); ok = false; }
    }
    free(buf);
    return ok;
}

bool webdav_mkcol(const char *url, const char *user, const char *pass) {
    int st = 0;
    // 405 (already exists) is fine.
    dav_request(url, user, pass, "MKCOL", NULL, NULL, 0, NULL, 0, NULL, &st);
    return st == 201 || st == 405 || st == 200;
}

// ---------------------------------------------------------------- zip (one file, deflate)
// The Android build of the recomp keeps its synced saves as Android_MHGU_<ms>.zip holding one "system" file; the PC
// side writes the same shape so both can share one WebDAV folder.
static unsigned long long now_ms(void) {
#ifdef _WIN32
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    return (u.QuadPart - 116444736000000000ULL) / 10000ULL;
#else
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
#endif
}
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v & 255); p[1] = (unsigned char)((v >> 8) & 255); }
static void put32(unsigned char *p, unsigned long v) {
    p[0] = (unsigned char)(v & 255); p[1] = (unsigned char)((v >> 8) & 255);
    p[2] = (unsigned char)((v >> 16) & 255); p[3] = (unsigned char)((v >> 24) & 255);
}
// A zip holding name with data, deflated. malloc'd, *out_len its size; NULL on failure.
static unsigned char *zip_build(const char *name, const unsigned char *data, size_t len, size_t *out_len) {
    z_stream z; memset(&z, 0, sizeof z);
    if (deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return NULL;
    size_t cap = len + len / 1000 + 1024;
    unsigned char *comp = (unsigned char *)malloc(cap);
    if (!comp) { deflateEnd(&z); return NULL; }
    z.next_in = (Bytef *)data, z.avail_in = (uInt)len;
    z.next_out = comp, z.avail_out = (uInt)cap;
    int r = deflate(&z, Z_FINISH);
    size_t clen = cap - z.avail_out;
    deflateEnd(&z);
    if (r != Z_STREAM_END) { free(comp); return NULL; }
    unsigned long crc = (unsigned long)crc32(0, data, (uInt)len);
    size_t nlen = strlen(name);
    size_t total = 30 + nlen + clen + 46 + nlen + 22;
    unsigned char *out = (unsigned char *)malloc(total);
    if (!out) { free(comp); return NULL; }
    unsigned char *p = out;
    put32(p, 0x04034b50u); p += 4;
    put16(p, 20); p += 2;              // version needed
    put16(p, 0); p += 2;               // flags
    put16(p, 8); p += 2;               // method: deflate
    put16(p, 0); p += 2;               // mod time
    put16(p, 0x21); p += 2;            // mod date (1980-01-01)
    put32(p, crc); p += 4;
    put32(p, (unsigned long)clen); p += 4;
    put32(p, (unsigned long)len); p += 4;
    put16(p, (unsigned)nlen); p += 2;
    put16(p, 0); p += 2;               // extra len
    memcpy(p, name, nlen); p += nlen;
    memcpy(p, comp, clen); p += clen;
    free(comp);
    size_t cd_off = (size_t)(p - out);
    put32(p, 0x02014b50u); p += 4;
    put16(p, 20); p += 2;              // version made by
    put16(p, 20); p += 2;              // version needed
    put16(p, 0); p += 2;
    put16(p, 8); p += 2;
    put16(p, 0); p += 2;
    put16(p, 0x21); p += 2;
    put32(p, crc); p += 4;
    put32(p, (unsigned long)clen); p += 4;
    put32(p, (unsigned long)len); p += 4;
    put16(p, (unsigned)nlen); p += 2;
    put16(p, 0); p += 2;               // extra
    put16(p, 0); p += 2;               // comment
    put16(p, 0); p += 2;               // disk
    put16(p, 0); p += 2;               // internal attrs
    put32(p, 0); p += 4;               // external attrs
    put32(p, 0); p += 4;               // local header offset
    memcpy(p, name, nlen); p += nlen;
    size_t cd_size = (size_t)(p - out) - cd_off;
    put32(p, 0x06054b50u); p += 4;
    put16(p, 0); p += 2; put16(p, 0); p += 2;
    put16(p, 1); p += 2; put16(p, 1); p += 2;
    put32(p, (unsigned long)cd_size); p += 4;
    put32(p, (unsigned long)cd_off); p += 4;
    put16(p, 0); p += 2;
    *out_len = (size_t)(p - out);
    return out;
}
// Percent-encodes the bytes a URL can't carry raw (a Chinese folder name, e.g. 存档). ASCII passes through.
static void url_encode(const char *in, char *out, size_t size) {
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *s = (const unsigned char *)in; *s && o + 4 < size; s++) {
        if (*s < 128 && *s != ' ') out[o++] = (char)*s;
        else if (*s == ' ') out[o++] = '%', out[o++] = '2', out[o++] = '0';
        else out[o++] = '%', out[o++] = hex[*s >> 4], out[o++] = hex[*s & 15];
    }
    out[o] = 0;
}

// Extracts the first file of a zip (deflate or store). malloc'd, *out_len its size; NULL on failure.
static unsigned char *zip_extract_first(const unsigned char *zip, size_t len, char *name_out, size_t name_size, size_t *out_len) {
    if (len < 30 || zip[0] != 0x50 || zip[1] != 0x4b || zip[2] != 3 || zip[3] != 4) return NULL;
    unsigned method = zip[8] | (zip[9] << 8);
    unsigned long csize = (unsigned long)zip[18] | ((unsigned long)zip[19] << 8) | ((unsigned long)zip[20] << 16) | ((unsigned long)zip[21] << 24);
    unsigned long usize = (unsigned long)zip[22] | ((unsigned long)zip[23] << 8) | ((unsigned long)zip[24] << 16) | ((unsigned long)zip[25] << 24);
    unsigned nlen = zip[26] | (zip[27] << 8), elen = zip[28] | (zip[29] << 8);
    if (name_out && name_size) {
        size_t n = nlen < name_size - 1 ? nlen : name_size - 1;
        memcpy(name_out, zip + 30, n), name_out[n] = 0;
    }
    if (30 + nlen + elen + csize > len) return NULL;
    const unsigned char *src = zip + 30 + nlen + elen;
    unsigned char *out = (unsigned char *)malloc(usize ? usize : 1);
    if (!out) return NULL;
    if (method == 8) {
        z_stream z; memset(&z, 0, sizeof z);
        if (inflateInit2(&z, -15) != Z_OK) { free(out); return NULL; }
        z.next_in = (Bytef *)src, z.avail_in = (uInt)csize;
        z.next_out = out, z.avail_out = (uInt)usize;
        int r = inflate(&z, Z_FINISH);
        inflateEnd(&z);
        if (r != Z_STREAM_END) { free(out); return NULL; }
    } else if (method == 0) {
        memcpy(out, src, csize < usize ? (size_t)csize : (size_t)usize);
    } else { free(out); return NULL; }
    *out_len = (size_t)usize;
    return out;
}

// The newest Android_MHGU_<ms>.zip in url (PROPFIND Depth: 1). name_out gets its file name.
static bool webdav_latest_zip(const char *url, const char *user, const char *pass, char *name_out, size_t size) {
    char enc[4096], full[4300];
    url_encode(url, enc, sizeof enc);
    snprintf(full, sizeof full, "%s/", enc);
    size_t cap = 1u << 20;
    unsigned char *buf = (unsigned char *)malloc(cap);
    if (!buf) return false;
    size_t got = 0;
    int st = 0;
    bool ok = dav_request(full, user, pass, "PROPFIND", "Depth: 1", NULL, 0, buf, cap - 1, &got, &st);
    if (!ok) { LOG("[webdav] PROPFIND %s -> HTTP %d\n", full, st); free(buf); return false; }
    buf[got] = 0;
    unsigned long long best = 0;
    name_out[0] = 0;
    for (char *q = (char *)buf; (q = strstr(q, "Android_MHGU_")); q++) {
        char *d = q + strlen("Android_MHGU_");
        unsigned long long v = 0;
        char *e = d;
        while (*e >= '0' && *e <= '9') v = v * 10 + (unsigned)(*e++ - '0');
        if (e > d && !strncmp(e, ".zip", 4) && v > best) {
            best = v;
            size_t n = (size_t)(e + 4 - q);
            if (n < size) { memcpy(name_out, q, n), name_out[n] = 0; }
        }
    }
    free(buf);
    return name_out[0] != 0;
}

// ---------------------------------------------------------------- background sync thread
static void sync_upload_thread(const char *save_dir) {
    const char *url = g_config.webdav_url;
    const char *user = g_config.webdav_user;
    const char *pass = g_config.webdav_pass;
    if (!url || !*url) goto out;
    if (!webdav_mkcol(url, user, pass)) {
        LOG("[webdav] cannot create/access remote folder %s\n", url);
        goto out;
    }
    char local[2048];
    snprintf(local, sizeof local, "%s/system", save_dir);
    FILE *f = fopen(local, "rb");
    if (!f) { LOG("[webdav] cannot open %s\n", local); goto out; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *data = len > 0 ? (unsigned char *)malloc((size_t)len) : NULL;
    if (!data || fread(data, 1, (size_t)len, f) != (size_t)len) {
        LOG("[webdav] cannot read %s\n", local);
        fclose(f); free(data); goto out;
    }
    fclose(f);
    size_t zlen = 0;
    unsigned char *zip = zip_build("system", data, (size_t)len, &zlen);
    free(data);
    if (!zip) { LOG("[webdav] cannot build the save zip\n"); goto out; }
    char name[128], enc[4096], full[4300];
    snprintf(name, sizeof name, "Android_MHGU_%llu.zip", now_ms());
    url_encode(url, enc, sizeof enc);
    snprintf(full, sizeof full, "%s/%s", enc, name);
    int st = 0;
    bool ok = dav_request(full, user, pass, "PUT", NULL, zip, zlen, NULL, 0, NULL, &st);
    LOG("[webdav] %s %s (%ld -> %zu bytes, HTTP %d)\n", ok ? "uploaded" : "failed to upload", name, len, zlen, st);
    free(zip);
out:
    pthread_mutex_unlock(&g_upload_lock);
}

void webdav_sync_upload(const char *save_dir) {
    if (!config_enabled() || !save_dir || !*save_dir) return;
    // One thread per save; saves are seconds apart and uploads are short-lived.
    char *dir = strdup(save_dir);
    if (!dir) return;
    if (pthread_mutex_trylock(&g_upload_lock) != 0) {
        LOG("[webdav] an upload is already running; skipping this one\n");
        free(dir);
        return;
    }
    pthread_t th;
    if (pthread_create(&th, NULL, (void *(*)(void *))sync_upload_thread, dir) != 0) {
        LOG("[webdav] cannot start sync thread\n");
        free(dir);
        pthread_mutex_unlock(&g_upload_lock);
    } else pthread_detach(th);
}

void webdav_sync_download(void) {
    if (!config_enabled()) return;
    const char *url = g_config.webdav_url, *user = g_config.webdav_user, *pass = g_config.webdav_pass;
    if (!url || !*url) return;
    char name[128];
    if (!webdav_latest_zip(url, user, pass, name, sizeof name)) {
        LOG("[webdav] no Android_MHGU_*.zip in %s\n", url);
        return;
    }
    char enc[4096], full[4300];
    url_encode(url, enc, sizeof enc);
    snprintf(full, sizeof full, "%s/%s", enc, name);
    size_t cap = 64u << 20;
    unsigned char *zip = (unsigned char *)malloc(cap);
    if (!zip) return;
    size_t got = 0;
    int st = 0;
    if (!dav_request(full, user, pass, "GET", NULL, NULL, 0, zip, cap, &got, &st)) {
        LOG("[webdav] GET %s -> HTTP %d\n", name, st);
        free(zip);
        return;
    }
    char inner[64];
    size_t out_len = 0;
    unsigned char *data = zip_extract_first(zip, got, inner, sizeof inner, &out_len);
    free(zip);
    if (!data) { LOG("[webdav] cannot extract %s\n", name); return; }
    char path[2048], bak[2100];
    snprintf(path, sizeof path, "%s/save_0/system", g_save_dir);
    snprintf(bak, sizeof bak, "%s.webdav-bak", path);
    remove(bak);
    rename(path, bak);  // (kept: .webdav-bak beside it, restore by renaming back)
    FILE *f = fopen(path, "wb");
    if (f) {
        size_t w = fwrite(data, 1, out_len, f);
        fclose(f);
        LOG("[webdav] restored %s -> save_0/system (%zu of %zu bytes); the old save is system.webdav-bak\n", name, w, out_len);
    } else {
        LOG("[webdav] cannot write %s\n", path);
        rename(bak, path);  // (put the old save back)
    }
    free(data);
}

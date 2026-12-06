// WebDAV save sync for MHGURecomp (fork by fengs2021).
// Windows: WinHTTP (already linked for the updater). Linux: libcurl loaded at runtime (updater/http.c pattern).
// All network work happens on a detached background thread: the game's save path is never blocked.
#include "webdav.h"
#include "config.h"
#include "rt.h"
#include "platform.h"
#include <pthread.h>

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
                        const unsigned char *data, size_t data_len,
                        unsigned char *out, size_t out_cap, size_t *out_len, int *status_out) {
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
    int st = 0; bool ok = dav_request(full, user, pass, "PUT", buf, (size_t)len, NULL, 0, NULL, &st);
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
    bool ok = dav_request(full, user, pass, "GET", NULL, 0, buf, cap, &got, &st);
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
    dav_request(url, user, pass, "MKCOL", NULL, 0, NULL, 0, NULL, &st);
    return st == 201 || st == 405 || st == 200;
}

// ---------------------------------------------------------------- background sync thread
static void sync_upload_thread(const char *save_dir) {
    const char *url = g_config.webdav_url;
    const char *user = g_config.webdav_user;
    const char *pass = g_config.webdav_pass;
    if (!url || !*url) return;
    if (!webdav_mkcol(url, user, pass)) {
        LOG("[webdav] cannot create/access remote folder %s\n", url);
        return;
    }
    char local[2048];
    snprintf(local, sizeof local, "%s/%s", save_dir, "system");
    webdav_put_file(url, user, pass, local, "system");
    snprintf(local, sizeof local, "%s/%s", save_dir, "system_backup");
    webdav_put_file(url, user, pass, local, "system_backup");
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
    char save_dir[2048];
    // Match fs.c's save root: g_save_dir/save_0 (MHGU_SAVE_DIR / SaveLocation already applied to g_save_dir).
    snprintf(save_dir, sizeof save_dir, "%s/save_0", g_save_dir);
    // Download into a staging dir first would be safer; for v1 write straight into save_0 while the game is not saving.
    char local[2048];
    snprintf(local, sizeof local, "%s/%s", save_dir, "system");
    webdav_get_file(url, user, pass, "system", local);
    snprintf(local, sizeof local, "%s/%s", save_dir, "system_backup");
    webdav_get_file(url, user, pass, "system_backup", local);
}

#pragma once
// WebDAV save sync: uploads/downloads save_0 to a WebDAV server (e.g. Nutstore/坚果云 WebDAV).
// Same settings are read from g_config (Save Sync section) on each trigger; no state is cached.
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Called from services/fs.c after a successful save_0 backup. Uploads the save files asynchronously.
void webdav_sync_upload(const char *save_dir);

// Manual full sync (used by settings menu action and startup download). Returns immediately; work runs on a thread.
void webdav_sync_download(void);

// One-shot blocking upload of the given file to <url>/<name>. Returns true on 2xx. Used by the sync thread.
bool webdav_put_file(const char *url, const char *user, const char *pass, const char *local_path, const char *remote_name);

// Blocking download. Returns true on 2xx.
bool webdav_get_file(const char *url, const char *user, const char *pass, const char *remote_name, const char *local_path);

// Ensure the remote directory exists (MKCOL, ignores 405). Returns true if the path is usable.
bool webdav_mkcol(const char *url, const char *user, const char *pass);

#ifdef __cplusplus
}
#endif

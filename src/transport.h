// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifdef _WIN32
#define MBEDTLS_CONFIG_FILE "wio_tls_config.h"
#include <bcrypt.h>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#endif
#include <mbedtls/ssl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <psa/crypto.h>

#define MAX_PAYLOAD 8192
#define KEY_BYTES 32
#define HANDSHAKE_MS 8000
enum frame_kind { SERIAL_BYTES = 1, MEMBERS = 2, ACTIVITY = 3 };

struct channel {
    SOCKET socket;
    mbedtls_ssl_context ssl;
    ULONGLONG deadline;
    bool authenticated, stalled;
    unsigned char id;
    ULONGLONG notify_after;
    unsigned char frame[3 + MAX_PAYLOAD];
    size_t used;
};

static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context random_source;
static mbedtls_ssl_config server_config, client_config;

#ifdef _WIN32
// Only the host may create the default key. Never replace a shared key implicitly.
static bool load_key(bool host, unsigned char *key)
{
    static wchar_t supplied[32768], full[32768];
    wchar_t local[MAX_PATH + 32];
    DWORD n = GetEnvironmentVariableW(L"WIO_KEY_FILE", supplied, _countof(supplied));
    if (n >= _countof(supplied)) return false;
    if (!n) {
        if (SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, local) != S_OK)
            return false;
        if (wcscat_s(local, _countof(local), L"\\wio")) return false;
        if (host && !CreateDirectoryW(local, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;
        DWORD attr = GetFileAttributesW(local);
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
            (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        if (wcscat_s(local, _countof(local), L"\\bridge.key")) return false;
    }

    // Only the fixed profile location can be created. An override is read-only.
    const wchar_t *path = n ? supplied : local;
    if (path[1] != L':' || (path[2] != L'\\' && path[2] != L'/') || wcschr(path + 2, L':'))
        return false;
    DWORD length = GetFullPathNameW(path, _countof(full), full, NULL);
    if (!length || length >= _countof(full)) return false;
    if (!n && wcscmp(local, full)) return false;
    if (!n && host) {
        HANDLE created = CreateFileW(full, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL, NULL);
        if (created != INVALID_HANDLE_VALUE) {
            DWORD wrote;
            bool ok = BCryptGenRandom(NULL, key, KEY_BYTES, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 &&
                      WriteFile(created, key, KEY_BYTES, &wrote, NULL) && wrote == KEY_BYTES;
            CloseHandle(created);
            if (ok) fprintf(stderr, "Created shared key in %%LOCALAPPDATA%%\\wio\\bridge.key\n");
            return ok;
        }
        if (GetLastError() != ERROR_FILE_EXISTS) return false;
    }
    HANDLE file = CreateFileW(full, GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD got;
    LARGE_INTEGER size;
    BY_HANDLE_FILE_INFORMATION info;
    bool ok = GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) &&
              !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
              GetFileSizeEx(file, &size) && size.QuadPart == KEY_BYTES &&
              ReadFile(file, key, KEY_BYTES, &got, NULL) && got == KEY_BYTES;
    CloseHandle(file);
    return ok;
}

#endif

static bool configure_tls(mbedtls_ssl_config *cfg, int role, const unsigned char *key)
{
    static const unsigned char identity[] = "wio-console-v1";
    mbedtls_ssl_config_init(cfg);
    if (mbedtls_ssl_config_defaults(cfg, role, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT)) return false;
    mbedtls_ssl_conf_rng(cfg, mbedtls_ctr_drbg_random, &random_source);
    mbedtls_ssl_conf_min_tls_version(cfg, MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_max_tls_version(cfg, MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_tls13_key_exchange_modes(cfg, MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_PSK_EPHEMERAL);
    return mbedtls_ssl_conf_psk(cfg, key, KEY_BYTES, identity, sizeof identity - 1) == 0;
}

static bool init_tls(const unsigned char *key)
{
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&random_source);
    return psa_crypto_init() == PSA_SUCCESS &&
           !mbedtls_ctr_drbg_seed(&random_source, mbedtls_entropy_func, &entropy, NULL, 0) &&
           configure_tls(&server_config, MBEDTLS_SSL_IS_SERVER, key) &&
           configure_tls(&client_config, MBEDTLS_SSL_IS_CLIENT, key);
}

static void free_tls(void)
{
    mbedtls_ssl_config_free(&server_config);
    mbedtls_ssl_config_free(&client_config);
    mbedtls_ctr_drbg_free(&random_source);
    mbedtls_entropy_free(&entropy);
    mbedtls_psa_crypto_free();
}

static int tls_send(void *ctx, const unsigned char *data, size_t n)
{
    int result = send(*(SOCKET *)ctx, (const char *)data, (int)n, 0);
    if (result >= 0) return result;
    return WSAGetLastError() == WSAEWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int tls_recv(void *ctx, unsigned char *data, size_t n)
{
    int result = recv(*(SOCKET *)ctx, (char *)data, (int)n, 0);
    if (result >= 0) return result;
    return WSAGetLastError() == WSAEWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static void close_channel(struct channel *c)
{
    if (!c) return;
    mbedtls_ssl_free(&c->ssl);
    closesocket(c->socket);
    free(c);
}

// Takes ownership of the socket, including on setup failure.
static struct channel *open_channel(SOCKET sock, const mbedtls_ssl_config *cfg)
{
    struct channel *c = calloc(1, sizeof *c);
    if (!c) { closesocket(sock); return NULL; }
    c->socket = sock;
    c->deadline = GetTickCount64() + HANDSHAKE_MS;
    mbedtls_ssl_init(&c->ssl);
#ifdef _WIN32
    u_long nonblocking = 1;
#else
    int nonblocking = 1;
#endif
    if (ioctlsocket(sock, FIONBIO, &nonblocking) || mbedtls_ssl_setup(&c->ssl, cfg)) {
        close_channel(c);
        return NULL;
    }
    mbedtls_ssl_set_bio(&c->ssl, &c->socket, tls_send, tls_recv, NULL);
    return c;
}

// Return 1 for completion, 0 for pending and -1 for a rejected connection.
static int handshake(struct channel *c)
{
    if (c->authenticated) return 1;
    if (GetTickCount64() >= c->deadline) return -1;
    int rc = mbedtls_ssl_handshake(&c->ssl);
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
    if (rc != 0) return -1;
    c->authenticated = true;
    return 1;
}

// Frames contain one type byte, a big-endian payload length, then binary data.
// Drop a stalled peer instead of holding up the UART or replaying a partial write.
static bool send_frame(struct channel *c, unsigned char type, const void *payload, size_t n)
{
    if (!c->authenticated || !n || n > MAX_PAYLOAD) return false;
    unsigned char buf[3 + MAX_PAYLOAD];
    buf[0] = type;
    buf[1] = (unsigned char)(n >> 8);
    buf[2] = (unsigned char)n;
    memcpy(buf + 3, payload, n);
    return mbedtls_ssl_write(&c->ssl, buf, n + 3) == (int)(n + 3);
}

static int read_frame(struct channel *c)
{
    if (!c->authenticated) return -1;
    for (;;) {
        size_t need = 3;
        if (c->used >= 3) {
            size_t len = (size_t)c->frame[1] * 256 + c->frame[2];
            if (!len || len > MAX_PAYLOAD) return -1;
            need += len;
            if (c->used == need) {
                c->used = 0;
                return (int)len;
            }
        }
        int n = mbedtls_ssl_read(&c->ssl, c->frame + c->used, need - c->used);
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
        if (n <= 0) return -1;
        c->used += (size_t)n;
    }
}

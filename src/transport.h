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

static bool use_tls;
#define MAX_PAYLOAD 8192
#define KEY_BYTES 32
#define HANDSHAKE_MS 8000
enum frame_kind { SERIAL_BYTES = 1, MEMBERS = 2, ACTIVITY = 3, HELLO = 4, CLIENT_ECHO = 5 };

#define NAME_SIZE 65
#ifdef _WIN32
#pragma comment(lib, "advapi32.lib")
#else
#include <pwd.h>
#endif

static bool name_char(unsigned char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-';
}

static bool valid_name(const unsigned char *name, size_t n)
{
    bool separator = false;
    if (!n || n >= NAME_SIZE) return false;
    for (size_t i = 0; i < n; i++) {
        if (name[i] == '@' && i && i + 1 < n && !separator) separator = true;
        else if (!name_char(name[i])) return false;
    }
    return separator;
}

static const char *local_name(void)
{
    static char name[NAME_SIZE];
    if (*name) return name;
    char host[256] = {0};
#ifdef _WIN32
    char user[257] = {0};
    DWORD len = sizeof user;
    if (!GetUserNameA(user, &len)) user[0] = 0;
#else
    struct passwd *pw = getpwuid(geteuid());
    const char *user = pw ? pw->pw_name : "";
#endif
    if (gethostname(host, sizeof host - 1)) host[0] = 0;
    snprintf(name, sizeof name, "%.31s@%.32s", *user ? user : "user", *host ? host : "host");
    for (char *c = name; *c; c++)
        if (*c != '@' && !name_char((unsigned char)*c)) *c = '_';
    if (!valid_name((unsigned char *)name, strlen(name))) memcpy(name, "user@host", 10);
    return name;
}

struct channel {
    SOCKET socket;
    mbedtls_ssl_context ssl;
    ULONGLONG deadline;
    bool authenticated, stalled, announced;
    char name[NAME_SIZE];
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
        if (SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, local) != S_OK)
            return false;
        const wchar_t *parts[] = {L"\\.ssh", L"\\wio"};
        for (int i = 0; i < 2; i++) {
            if (wcscat_s(local, _countof(local), parts[i])) return false;
            if (host && !CreateDirectoryW(local, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
                return false;
            DWORD attr = GetFileAttributesW(local);
            if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
                (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        }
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
            if (ok) fprintf(stderr, "Created shared key in %%USERPROFILE%%\\.ssh\\wio\\bridge.key\n");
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
    static const unsigned char identity[] = "wio-console-v2";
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
    if (ioctlsocket(sock, FIONBIO, &nonblocking) || (use_tls && mbedtls_ssl_setup(&c->ssl, cfg))) {
        close_channel(c);
        return NULL;
    }
    if (use_tls) mbedtls_ssl_set_bio(&c->ssl, &c->socket, tls_send, tls_recv, NULL);
    return c;
}

// Frames contain one type byte, a big-endian payload length, then binary data.
// Drop a stalled peer instead of holding up the UART or replaying a partial write.
static bool send_frame(struct channel *c, unsigned char type, const void *payload, size_t n)
{
    if (!c->announced || !n || n > MAX_PAYLOAD) return false;
    unsigned char buf[3 + MAX_PAYLOAD];
    buf[0] = type;
    buf[1] = (unsigned char)(n >> 8);
    buf[2] = (unsigned char)n;
    memcpy(buf + 3, payload, n);
    if (!use_tls) return tls_send(&c->socket, buf, n + 3) == (int)(n + 3);
    return mbedtls_ssl_write(&c->ssl, buf, n + 3) == (int)(n + 3);
}

static int read_frame(struct channel *c)
{
    if (!c->announced) return -1;
    for (;;) {
        size_t need = 3;
        if (c->used >= 3) {
            size_t len = (size_t)c->frame[1] * 256 + c->frame[2];
            if (!len || len > MAX_PAYLOAD) return -1;
            if (!c->authenticated && (c->frame[0] != HELLO || len >= NAME_SIZE)) return -1;
            need += len;
            if (c->used == need) {
                c->used = 0;
                return (int)len;
            }
        }
        int n = !use_tls ? tls_recv(&c->socket, c->frame + c->used, need - c->used) :
                mbedtls_ssl_read(&c->ssl, c->frame + c->used, need - c->used);
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
        if (n <= 0) return -1;
        c->used += (size_t)n;
    }
}

// Both peers exchange printable labels before accepting serial data.
static int handshake(struct channel *c)
{
    if (c->authenticated) return 1;
    if (GetTickCount64() >= c->deadline) return -1;
    if (!c->announced) {
        int rc = use_tls ? mbedtls_ssl_handshake(&c->ssl) : 0;
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
        if (rc != 0) return -1;
        c->announced = true;
        const char *name = local_name();
        if (!send_frame(c, HELLO, name, strlen(name))) return -1;
    }
    int n = read_frame(c);
    if (n <= 0) return n;
    if (c->frame[0] != HELLO || !valid_name(c->frame + 3, (size_t)n)) return -1;
    memcpy(c->name, c->frame + 3, (size_t)n);
    c->name[n] = 0;
    c->authenticated = true;
    return 1;
}

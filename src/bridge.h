// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
static char hostname[256], service[6];

static bool set_service(const char *s)
{
    size_t n = strlen(s);
    if (!n || n >= sizeof service || strspn(s, "0123456789") != n) return false;
    int port = atoi(s);
    if (port < 1 || port > 65535) return false;
    memcpy(service, s, n + 1);
    return true;
}

static bool endpoint(const char *host)
{
    const char *colon = strrchr(host, ':');
    if (!colon) return false;
    const char *end = colon;
    if (*host == '[') {
        if (colon[-1] != ']') return false;
        host++;
        end--;
    } else if (strchr(host, ':') != colon) return false;
    if (end <= host || (size_t)(end - host) >= sizeof hostname) return false;
    memcpy(hostname, host, end - host);
    hostname[end - host] = 0;
    return set_service(colon + 1);
}

static SOCKET dial(void)
{
    struct addrinfo hints = {0}, *addresses;
    hints.ai_socktype = SOCK_STREAM;
    int err = getaddrinfo(hostname, service, &hints, &addresses);
    if (err) { WSASetLastError(err); return INVALID_SOCKET; }
    SOCKET sock = INVALID_SOCKET;
    for (struct addrinfo *a = addresses; a; a = a->ai_next) {
        sock = socket(a->ai_family, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) { err = WSAGetLastError(); continue; }
#ifdef _WIN32
        DWORD timeout = 3000;
#else
        struct timeval timeout = {3, 0};
#endif
        if (!setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (char *)&timeout, sizeof timeout) &&
            !connect(sock, a->ai_addr, (int)a->ai_addrlen)) break;
        err = WSAGetLastError();
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
    freeaddrinfo(addresses);
    if (sock == INVALID_SOCKET) WSASetLastError(err);
    return sock;
}

#define MAX_PEERS 8
#include "status.h"
static bool membership_changed;
static ULONGLONG host_notify_after;
static SOCKET listener = INVALID_SOCKET;
static struct channel *peers[MAX_PEERS];
static int peer_count;
static int family;
static char bind_address[INET6_ADDRSTRLEN];

static bool bridge_address(const char *spec)
{
    if (!strncmp(spec, "inet:", 5)) family = AF_INET;
    else if (!strncmp(spec, "inet6:", 6)) family = AF_INET6;
    else return false;
    spec += family == AF_INET ? 5 : 6;
    if (set_service(spec)) {
        snprintf(bind_address, sizeof bind_address, "%s", family == AF_INET ? "0.0.0.0" : "::");
        return true;
    }
    if (!endpoint(spec) || strlen(hostname) >= sizeof bind_address) return false;
    memcpy(bind_address, hostname, strlen(hostname) + 1);
    struct in6_addr address;
    return inet_pton(family, bind_address, &address) == 1;
}

static bool start_bridge(void)
{
    struct addrinfo hints = {0}, *addr;
    hints.ai_family = family;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
    hints.ai_socktype = SOCK_STREAM;
    int err = getaddrinfo(bind_address, service, &hints, &addr);
    if (err) { WSASetLastError(err); return false; }
    listener = socket(family, SOCK_STREAM, IPPROTO_TCP);
#ifdef _WIN32
    BOOL exclusive = TRUE;
    u_long nonblocking = 1;
#else
    int nonblocking = 1;
#endif
    bool ok = listener != INVALID_SOCKET &&
#ifdef _WIN32
        !setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof exclusive) &&
#endif
        !bind(listener, addr->ai_addr, (int)addr->ai_addrlen) &&
        !listen(listener, MAX_PEERS) && !ioctlsocket(listener, FIONBIO, &nonblocking);
    err = WSAGetLastError();
    freeaddrinfo(addr);
    if (!ok) {
        if (listener != INVALID_SOCKET) closesocket(listener);
        listener = INVALID_SOCKET;
        WSASetLastError(err);
    }
    return ok;
}

static void drop_peer(int i)
{
    if (peers[i]->authenticated) membership_changed = true;
    close_channel(peers[i]);
    peers[i] = peers[--peer_count];
}

static void stop_bridge(void)
{
    host_notify_after = 0;
    while (peer_count) drop_peer(0);
    membership_changed = false;
    closesocket(listener);
    listener = INVALID_SOCKET;
}

static void assign_id(struct channel *c)
{
    bool taken[MAX_PEERS + 1] = {0};
    for (int i = 0; i < peer_count; i++) taken[peers[i]->id] = true;
    for (unsigned char id = 1; id <= MAX_PEERS; id++) {
        if (taken[id]) continue;
        c->id = id;
        membership_changed = true;
        return;
    }
}

static void announce_members(void)
{
    while (membership_changed) {
        membership_changed = false;
        unsigned char count = 0;
        memset(session_names, 0, sizeof session_names);
        snprintf(session_names[0], NAME_SIZE, "%s", local_name());
        for (int j = 0; j < peer_count; j++)
            if (peers[j]->id) memcpy(session_names[peers[j]->id], peers[j]->name, NAME_SIZE);
        for (int i = 0; i < peer_count; i++) if (peers[i]->authenticated) count++;
        for (int i = peer_count - 1; i >= 0; i--) {
            struct channel *c = peers[i];
            unsigned char data[2 + sizeof session_names] = {count, c->id};
            memcpy(data + 2, session_names, sizeof session_names);
            if (c->authenticated && !send_frame(c, MEMBERS, data, sizeof data)) drop_peer(i);
        }
        if (!membership_changed) status_count(count, 0);
    }
}

// Coalesce bursts, never include keystrokes and exclude the sender.
static void announce_writer(struct channel *source)
{
    ULONGLONG *next = source ? &source->notify_after : &host_notify_after;
    ULONGLONG now = GetTickCount64();
    if (*next > now) return;
    *next = now + 750;
    unsigned char writer = source ? source->id : 0;
    if (source) status_alert(writer);
    for (int i = 0; i < peer_count; i++) {
        struct channel *c = peers[i];
        if (c != source && c->authenticated && !send_frame(c, ACTIVITY, &writer, 1))
            c->stalled = true; // defer removal until the current iteration finishes
    }
}

static int client_read(struct channel *remote, char *data)
{
    int n = read_frame(remote);
    if (n <= 0) return n;
    unsigned char *payload = remote->frame + 3;
    switch (remote->frame[0]) {
    case SERIAL_BYTES:
        memcpy(data, payload, (size_t)n);
        return n;
    case MEMBERS:
        if (n != 2 + (int)sizeof session_names || !payload[0] || payload[0] > MAX_PEERS ||
            !payload[1] || payload[1] > MAX_PEERS) return -1;
        for (int i = 0; i <= MAX_PEERS; i++) {
            unsigned char *entry = payload + 2 + i * NAME_SIZE;
            unsigned char *end = memchr(entry, 0, NAME_SIZE);
            if (!end || (*entry && !valid_name(entry, (size_t)(end - entry)))) return -1;
        }
        memcpy(session_names, payload + 2, sizeof session_names);
        status_count(payload[0], payload[1]);
        return 0;
    case ACTIVITY:
        if (n != 1 || payload[0] > MAX_PEERS) return -1;
        status_alert(payload[0]);
        return 0;
    default: return -1;
    }
}

// Keep slow clients from blocking serial reads or other clients.
static bool bridge_io(HANDLE port, const char *data, int size)
{
    SOCKET incoming = accept(listener, NULL, NULL);
    if (incoming != INVALID_SOCKET) {
        if (peer_count == MAX_PEERS) closesocket(incoming);
        else {
            struct channel *c = open_channel(incoming, &server_config);
            if (c) peers[peer_count++] = c;
        }
    } else if (WSAGetLastError() != WSAEWOULDBLOCK) return false;

    for (int i = peer_count - 1; i >= 0; i--) {
        struct channel *c = peers[i];
        if (c->stalled) { drop_peer(i); continue; }
        int state = handshake(c);
        if (!state) continue;
        if (state < 0) { drop_peer(i); continue; }
        if (!c->id) assign_id(c);
        int n = read_frame(c);
        if (n < 0 || (n && c->frame[0] != SERIAL_BYTES)) { drop_peer(i); continue; }
        if (n && !write_all(port, (const char *)c->frame + 3, (DWORD)n)) return false;
        if (n) announce_writer(c);
        if (size && !send_frame(c, SERIAL_BYTES, data, (size_t)size)) drop_peer(i);
    }
    announce_members();
    return true;
}

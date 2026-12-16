// SPDX-License-Identifier: GPL-2.0-or-later
#define main wio_main
#include "../src/windows.c"
#undef main
#include <assert.h>

static const int *keys;

static int scripted_key(void)
{
    int key = *keys++;
    assert(key);
    return key;
}

static void picker(void)
{
    KEY_EVENT_RECORD zeros = {0};
    zeros.wRepeatCount = 3;
    zeros.uChar.AsciiChar = '0';
    for (int i = 0; i < 3; i++) assert(consume_key(&zeros) == '0');
    assert(!zeros.wRepeatCount);
    struct option_t defaults = option;
    char *plain[] = {"wio"};
    char *serial[] = {"wio", "-b", "9600"};
    char *invalid[] = {"wio", "COM0"};
    assert(parse_args(1, plain) == PICK_ANY);
    assert(parse_args(3, serial) == PICK_SERIAL && option.baudrate == 9600);
    assert(parse_args(2, invalid) == 0);
    const int ports[] = {3, 101};
    const int direct[] = {DOWN, '\r', 0};
    const int refresh[] = {'R', 0};
    const int cancel[] = {'\r', 27, 27, 0};
    const int bridge_keys[] = {UP, '\r', '\r', 0};
    const int client_keys[] = {'\r', 'x', '\r', 'h', ':', '8', '1', '\b', '0', '\r', 0};
    keys = direct;
    assert(pick_from(ports, 2, false, scripted_key) == 101);
    keys = refresh;
    assert(pick_from(NULL, 0, false, scripted_key) == REFRESH);
    keys = cancel;
    assert(pick_from(NULL, 0, true, scripted_key) == CANCEL);
    keys = bridge_keys;
    assert(pick_from(ports, 2, false, scripted_key) == 101);
    assert(!strcmp(option.socket, "inet:127.0.0.1:5000"));
    option = defaults;
    keys = client_keys;
    assert(pick_from(NULL, 0, true, scripted_key) == TCP_CLIENT);
    assert(!strcmp(hostname, "h") && !strcmp(service, "80"));
}

static void settings(void)
{
    assert(endpoint("localhost:65535") && !strcmp(service, "65535"));
    assert(endpoint("[::1]:00001") && !strcmp(service, "00001"));
    assert(!endpoint("host:65536") && !endpoint("host:000001"));
    assert(!endpoint("host:0") && !endpoint("host:") && !endpoint("host:12a"));
    assert(bridge_address("inet:65535") && !strcmp(service, "65535"));
    assert(!bridge_address("inet:000001") && !bridge_address("inet:65536"));
    DCB d = {0};
    configure(&d);
    assert(d.BaudRate == 115200 && d.ByteSize == 8 && d.StopBits == ONESTOPBIT);
    assert(d.Parity == NOPARITY && !d.fParity && !d.fOutxCtsFlow && !d.fInX && !d.fOutX);
    assert(!option.local_echo && !option.no_reconnect);
    assert(port_number("COM1") == 1 && port_number("com12:") == 12);
    assert(port_number("\\\\?\\COM1024") == 1024);
    assert(!port_number("COM0") && !port_number("COM3.txt") && !port_number("COM4294967296"));

    char *args[] = {"wio", "-enb9600", "\\\\.\\COM23", "--parity=even", "-d", "7",
                    "--stopbits", "2", "-f", "hard"};
    assert(parse_args((int)_countof(args), args) == 23);
    configure(&d);
    assert(d.BaudRate == 9600 && d.ByteSize == 7 && d.StopBits == TWOSTOPBITS);
    assert(d.fParity && d.Parity == EVENPARITY && option.no_reconnect && option.local_echo);
    assert(d.fOutxCtsFlow && d.fRtsControl == RTS_CONTROL_HANDSHAKE);
    option.flow = FLOW_SOFT;
    configure(&d);
    assert(!d.fOutxCtsFlow && d.fInX && d.fOutX && d.XonChar == 17 && d.XoffChar == 19);
}

// A duplex pipe stands in for a device. Bound the test if a read stalls.
static const char message[] = "\0\xff\r\n\x14q";
static DWORD WINAPI peer(void *handle)
{
    char data[sizeof message];
    DWORD got;
    assert(write_all(handle, message, sizeof message));
    assert(ReadFile(handle, data, sizeof data, &got, NULL));
    assert(got == sizeof message && !memcmp(data, message, got));
    assert(WaitForSingleObject(consumed, 2000) == WAIT_OBJECT_0);
    length = 0;
    SetEvent(ready);
    assert(write_all(handle, message, sizeof message));
    return 0;
}

static void transfer(void)
{
    char name[128];
    snprintf(name, sizeof name, "\\\\.\\pipe\\wio-test-%lu", GetCurrentProcessId());
    HANDLE server = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_REJECT_REMOTE_CLIENTS,
                                     1, 4096, 4096, 0, NULL);
    assert(server != INVALID_HANDLE_VALUE);
    HANDLE port = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    assert(port != INVALID_HANDLE_VALUE);
    HANDLE capture;
    assert(CreatePipe(&capture, &output, NULL, 0));
    option.local_echo = false;
    memcpy(keyboard, message, sizeof message);
    length = sizeof message;
    ready = CreateEvent(NULL, FALSE, TRUE, NULL);
    consumed = CreateEvent(NULL, FALSE, FALSE, NULL);
    HANDLE worker = CreateThread(NULL, 0, peer, server, 0, NULL);
    assert(worker && session(port, NULL) == DONE);
    assert(WaitForSingleObject(worker, 2000) == WAIT_OBJECT_0);
    char data[2 * sizeof message];
    DWORD got;
    assert(ReadFile(capture, data, sizeof data, &got, NULL));
    assert(got == sizeof data && !memcmp(data, message, sizeof message));
    assert(!memcmp(data + sizeof message, message, sizeof message));
}

static struct channel *join_bridge(HANDLE serial, struct sockaddr_storage *addr, int len,
                                   mbedtls_ssl_config *config)
{
    SOCKET sock = socket(family, SOCK_STREAM, IPPROTO_TCP);
    assert(!connect(sock, (struct sockaddr *)addr, len));
    int before = peer_count;
    struct channel *client = open_channel(sock, config);
    assert(client);
    for (;;) {
        int state = handshake(client);
        assert(bridge_io(serial, NULL, 0));
        if (state < 0 || peer_count == before) {
            close_channel(client);
            return NULL;
        }
        if (state && peers[before]->authenticated) return client;
        Sleep(1);
    }
}

static int next_frame(struct channel *client)
{
    int n;
    char tmp[MAX_PAYLOAD];
    while (!(n = client_read(client, tmp))) Sleep(1);
    return n;
}

static void bridge(const char *spec)
{
    assert(bridge_address(spec));
    strcpy(service, "0"); // Let Windows allocate a loopback port.
    assert(start_bridge());
    struct sockaddr_storage addr;
    int len = sizeof addr;
    assert(!getsockname(listener, (struct sockaddr *)&addr, &len));
    HANDLE capture, serial;
    assert(CreatePipe(&capture, &serial, NULL, 0));
    // Neither plaintext nor a different 256-bit secret may reach the UART.
    SOCKET plain = socket(family, SOCK_STREAM, IPPROTO_TCP);
    assert(!connect(plain, (struct sockaddr *)&addr, len));
    assert(send(plain, message, sizeof message, 0) == sizeof message);
    closesocket(plain);
    do { assert(bridge_io(serial, NULL, 0)); } while (peer_count);
    unsigned char wrong[KEY_BYTES] = {1};
    mbedtls_ssl_config bad;
    assert(configure_tls(&bad, MBEDTLS_SSL_IS_CLIENT, wrong));
    assert(!join_bridge(serial, &addr, len, &bad));
    mbedtls_ssl_config_free(&bad);
    DWORD idle;
    assert(!peer_count && PeekNamedPipe(capture, NULL, 0, NULL, &idle, NULL) && idle == 0);
    struct channel *clients[MAX_PEERS];
    for (int i = 0; i < MAX_PEERS; i++) {
        clients[i] = join_bridge(serial, &addr, len, &client_config);
        assert(clients[i] && peer_count == i + 1);
    }
    // A saturated bridge closes the extra connection without evicting a peer.
    SOCKET extra = socket(family, SOCK_STREAM, IPPROTO_TCP);
    assert(!connect(extra, (struct sockaddr *)&addr, len));
    assert(bridge_io(serial, NULL, 0));
    char probe;
    assert(recv(extra, &probe, 1, 0) == 0);
    assert(peer_count == MAX_PEERS);
    closesocket(extra);

    close_channel(clients[0]);
    while (peer_count == MAX_PEERS) assert(bridge_io(serial, NULL, 0));
    clients[0] = join_bridge(serial, &addr, len, &client_config);
    assert(clients[0] && peer_count == MAX_PEERS);
    assert(view.count == MAX_PEERS);
    assert(bridge_io(serial, message, sizeof message));
    for (int i = 0; i < MAX_PEERS; i++) {
        char bytes[sizeof message];
        assert(next_frame(clients[i]) == sizeof bytes);
        assert(view.count == MAX_PEERS && view.self == i + 1);
        memcpy(bytes, clients[i]->frame + 3, sizeof bytes);
        assert(!memcmp(bytes, message, sizeof bytes));
        assert(send_frame(clients[i], SERIAL_BYTES, message, sizeof message));
        DWORD available = 0;
        while (available < sizeof bytes) {
            assert(bridge_io(serial, NULL, 0));
            assert(PeekNamedPipe(capture, NULL, 0, NULL, &available, NULL));
        }
        assert(ReadFile(capture, bytes, sizeof bytes, &available, NULL));
        assert(available == sizeof bytes && !memcmp(bytes, message, sizeof bytes));
        assert(view.writer == i + 1);
    }
    // Each client got exactly seven one-byte alerts, never its own keystrokes.
    announce_writer(NULL);
    assert(bridge_io(serial, message, sizeof message));
    for (int i = 0; i < MAX_PEERS; i++) {
        for (int sender = 1; sender <= MAX_PEERS + 1; sender++) {
            if (sender == i + 1) continue;
            int n;
            while (!(n = read_frame(clients[i]))) Sleep(1);
            assert(n == 1 && clients[i]->frame[0] == ACTIVITY);
            assert(clients[i]->frame[3] == (sender > MAX_PEERS ? 0 : sender));
        }
        assert(next_frame(clients[i]) == sizeof message);
        assert(!memcmp(clients[i]->frame + 3, message, sizeof message));
    }
    // Forged control frames from clients must never reach the serial device.
    assert(send_frame(clients[0], ACTIVITY, message, 1));
    while (peer_count == MAX_PEERS) assert(bridge_io(serial, NULL, 0));
    assert(view.count == MAX_PEERS - 1);
    assert(PeekNamedPipe(capture, NULL, 0, NULL, &idle, NULL) && idle == 0);
    view.expires = GetTickCount64();
    status_draw();
    assert(!view.expires);
    for (int i = 0; i < MAX_PEERS; i++) close_channel(clients[i]);
    stop_bridge();
    CloseHandle(capture);
    CloseHandle(serial);
}

int main(void)
{
    WSADATA wsa;
    assert(!WSAStartup(MAKEWORD(2,2), &wsa));
    unsigned char test_key[KEY_BYTES] = {42};
    unsigned char loaded[KEY_BYTES];
    wchar_t temp[MAX_PATH], file[MAX_PATH];
    assert(GetTempPathW(MAX_PATH, temp));
    assert(GetTempFileNameW(temp, L"wio", 0, file));
    assert(SetEnvironmentVariableW(L"WIO_KEY_FILE", file));
    assert(!load_key(true, loaded));
    FILE *stream = _wfopen(file, L"wb");
    assert(stream && fwrite(test_key, 1, KEY_BYTES, stream) == KEY_BYTES);
    assert(!fclose(stream));
    assert(load_key(false, loaded) && !memcmp(loaded, test_key, KEY_BYTES));
    assert(DeleteFileW(file));
    assert(!load_key(true, loaded) && GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES);
    use_tls = true;
    assert(init_tls(test_key));
    assert(!bridge_address("inet:65536") && !bridge_address("inet6:0"));
    assert(bridge_address("inet:5000") && !strcmp(bind_address, "0.0.0.0"));
    bridge("inet:127.0.0.1:5000");
    bridge("inet6:[::1]:5000");
    free_tls();
    WSACleanup();
    puts("IPv4 and IPv6 multi-client bridge passed");
    char directory[MAX_PATH], filename[MAX_PATH];
    assert(GetTempPathA(MAX_PATH, directory));
    assert(GetTempFileNameA(directory, "wio", 0, filename));
    log_path = "boot.log:extra";
    assert(!open_log());
    log_path = filename;
    assert(open_log() && log_received("a\0", 2));
    assert(CloseHandle(log_handle));
    assert(open_log() && log_received("b", 1));
    assert(CloseHandle(log_handle));
    stream = fopen(filename, "rb");
    char bytes[4];
    assert(stream && fread(bytes, 1, sizeof bytes, stream) == 3 && !memcmp(bytes, "a\0b", 3));
    assert(!fclose(stream) && DeleteFileA(filename));
    log_path = NULL;
    puts("Binary session log append passed");
    picker();
    settings();
    transfer();
    puts("Settings and duplex binary transfer passed");
    return 0;
}

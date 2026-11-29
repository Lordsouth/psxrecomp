#include "debug_socket_io.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <thread>
#include <cstdio>
#include <string>

using namespace std::chrono_literals;
static int running(void *ctx) { return static_cast<std::atomic<int> *>(ctx)->load(); }
static PsxDebugSocket listener(unsigned short *port) {
    auto s = socket(AF_INET, SOCK_STREAM, 0);
    assert(s != PSX_DEBUG_SOCKET_INVALID);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(s, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0);
    assert(listen(s, 16) == 0);
    assert(psx_debug_socket_nonblocking(s, 1));
#ifdef _WIN32
    int size = sizeof addr;
#else
    socklen_t size = sizeof addr;
#endif
    assert(getsockname(s, reinterpret_cast<sockaddr *>(&addr), &size) == 0);
    *port = ntohs(addr.sin_port);
    return s;
}
static PsxDebugSocket connect_to(unsigned short port) {
    auto s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    assert(connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0);
    return s;
}
int main() {
#ifdef _WIN32
    WSADATA wsa;
    assert(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#endif
    for (int cycle = 0; cycle < 3; ++cycle) {
        unsigned short port;
        auto ls = listener(&port);
        std::atomic<int> live{1};
        auto pending = std::async(std::launch::async, [&] {
            return psx_debug_socket_accept(ls, running, &live);
        });
        assert(pending.wait_for(350ms) == std::future_status::timeout);
        live = 0;
        assert(pending.wait_for(1500ms) == std::future_status::ready);
        assert(pending.get() == PSX_DEBUG_SOCKET_INVALID);
        psx_debug_socket_close(ls);
    }
    for (int partial = 0; partial < 2; ++partial) {
        unsigned short port;
        auto ls = listener(&port);
        std::atomic<int> live{1};
        auto peer = connect_to(port);
        auto worker = std::async(std::launch::async, [&] {
            auto client = psx_debug_socket_accept(ls, running, &live);
            assert(client != PSX_DEBUG_SOCKET_INVALID);
            char buf[128];
            int n = psx_debug_socket_recv_line(client, buf, sizeof buf, running, &live);
            psx_debug_socket_close(client);
            return n;
        });
        if (partial) assert(send(peer, "{\"cmd\":", 7, 0) == 7);
        assert(worker.wait_for(350ms) == std::future_status::timeout);
        live = 0;
        assert(worker.wait_for(1500ms) == std::future_status::ready);
        assert(worker.get() == -1);
        psx_debug_socket_close(peer);
        psx_debug_socket_close(ls);
    }
    unsigned short port;
    auto ls = listener(&port);
    std::atomic<int> live{1};
    auto peer = connect_to(port);
    auto worker = std::async(std::launch::async, [&] {
        auto client = psx_debug_socket_accept(ls, running, &live);
        char buf[128];
        int n = psx_debug_socket_recv_line(client, buf, sizeof buf, running, &live);
        assert(n == 14 && std::string(buf) == "{\"cmd\":\"ping\"}");
        assert(send(client, "pong\n", 5, 0) == 5);
        psx_debug_socket_close(client);
    });
    std::this_thread::sleep_for(350ms);
    assert(send(peer, "{\"cmd\":", 7, 0) == 7);
    std::this_thread::sleep_for(350ms);
    assert(send(peer, "\"ping\"}\n", 8, 0) == 8);
    assert(worker.wait_for(1500ms) == std::future_status::ready);
    worker.get();
    char pong[8]{};
    assert(recv(peer, pong, sizeof pong, 0) == 5);
    assert(std::string(pong) == "pong\n");
    psx_debug_socket_close(peer);
    psx_debug_socket_close(ls);
    /* finish: the client closes first (so its side keeps TIME_WAIT); a client that holds on is bounded; a cancel
     * returns at once. 0 = client reads and closes, 1 = client holds, 2 = cancelled while it holds. */
    for (int mode = 0; mode < 3; ++mode) {
        unsigned short fport;
        auto fls = listener(&fport);
        std::atomic<int> flive{1};
        auto fpeer = connect_to(fport);
        auto t0 = std::chrono::steady_clock::now();
        auto fin = std::async(std::launch::async, [&] {
            auto client = psx_debug_socket_accept(fls, running, &flive);
            assert(send(client, "ok\n", 3, 0) == 3);
            return psx_debug_socket_finish(client, 1000, running, &flive);
        });
        char got[4]{};
        assert(recv(fpeer, got, 3, 0) == 3 && std::string(got) == "ok\n");
        if (mode == 0) psx_debug_socket_close(fpeer);
        if (mode == 2) { std::this_thread::sleep_for(300ms); flive = 0; }
        assert(fin.wait_for(2500ms) == std::future_status::ready);
        int first = fin.get();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (mode == 0) assert(first == 1 && ms < 600);
        if (mode == 1) assert(first == 0 && ms >= 900 && ms < 2000);
        if (mode == 2) assert(first == 0 && ms < 900);
        if (mode != 0) {
            assert(recv(fpeer, got, 1, 0) == 0);   /* the server did close: the client sees its FIN */
            psx_debug_socket_close(fpeer);
        }
        psx_debug_socket_close(fls);
    }
#ifdef _WIN32
    WSACleanup();
#endif
    puts("debug socket: idle/partial shutdown, delayed fragments, response, repeated initialization and client-first finish PASS");
}

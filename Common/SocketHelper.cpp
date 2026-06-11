#include "pch.h"
#include "SocketHelper.h"

namespace NAT {

bool SocketHelper::Initialize() {
    WSADATA wsaData;
    return WSAStartup(MAKEWORD(2, 2), &wsaData) == 0;
}

void SocketHelper::Cleanup() {
    WSACleanup();
}

SOCKET SocketHelper::CreateTcpSocket(AddressFamily family) {
    switch (family) {
        case AddressFamily::IPv6:
            return socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
        case AddressFamily::Any:
            return socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
        default:
            return socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    }
}

SOCKET SocketHelper::CreateUdpSocket(AddressFamily family) {
    switch (family) {
        case AddressFamily::IPv6:
            return socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
        case AddressFamily::Any:
            return socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
        default:
            return socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    }
}

bool SocketHelper::SetNonBlocking(SOCKET sock, bool nonBlocking) {
    u_long mode = nonBlocking ? 1 : 0;
    return ioctlsocket(sock, FIONBIO, &mode) == 0;
}

bool SocketHelper::SetReuseAddr(SOCKET sock) {
    int opt = 1;
    return setsockopt(sock, SOL_SOCKET, SO_REUSEADDR,
                      reinterpret_cast<const char*>(&opt), sizeof(opt)) == 0;
}

bool SocketHelper::SetKeepAlive(SOCKET sock, int interval) {
    int opt = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE,
                   reinterpret_cast<const char*>(&opt), sizeof(opt)) != 0) {
        return false;
    }

    tcp_keepalive keepalive;
    keepalive.onoff = 1;
    keepalive.keepalivetime = interval * 1000;
    keepalive.keepaliveinterval = interval * 1000;

    DWORD bytesReturned;
    return WSAIoctl(sock, SIO_KEEPALIVE_VALS, &keepalive, sizeof(keepalive),
                    nullptr, 0, &bytesReturned, nullptr, nullptr) == 0;
}

bool SocketHelper::SetDualStack(SOCKET sock, bool enable) {
    int opt = enable ? 1 : 0;
    return setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY,
                      reinterpret_cast<const char*>(&opt), sizeof(opt)) == 0;
}

bool SocketHelper::Connect(SOCKET sock, const std::string& ip, uint16_t port, int timeoutMs) {
    if (IsIPv6Address(ip)) {
        return ConnectIPv6(sock, ip, port, timeoutMs);
    }

    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);

    SetNonBlocking(sock, true);

    int result = connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if (result == SOCKET_ERROR) {
        if (WSAGetLastError() != WSAEWOULDBLOCK) {
            return false;
        }

        fd_set writeSet;
        FD_ZERO(&writeSet);
        FD_SET(sock, &writeSet);

        timeval timeout;
        timeout.tv_sec = timeoutMs / 1000;
        timeout.tv_usec = (timeoutMs % 1000) * 1000;

        result = select(0, nullptr, &writeSet, nullptr, &timeout);
        if (result <= 0) {
            return false;
        }

        int error = 0;
        int len = sizeof(error);
        getsockopt(sock, SOL_SOCKET, SO_ERROR,
                   reinterpret_cast<char*>(&error), &len);
        if (error != 0) {
            return false;
        }
    }

    SetNonBlocking(sock, false);
    return true;
}

bool SocketHelper::Bind(SOCKET sock, uint16_t port, const std::string& ip) {
    if (!ip.empty() && IsIPv6Address(ip)) {
        return BindIPv6(sock, port, ip);
    }

    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ip.empty() ? INADDR_ANY : inet_addr(ip.c_str());
    addr.sin_port = htons(port);

    return bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0;
}

bool SocketHelper::Listen(SOCKET sock, int backlog) {
    return listen(sock, backlog) == 0;
}

int SocketHelper::Send(SOCKET sock, const uint8_t* data, size_t size) {
    return send(sock, reinterpret_cast<const char*>(data), static_cast<int>(size), 0);
}

int SocketHelper::Recv(SOCKET sock, uint8_t* buffer, size_t bufferSize) {
    return recv(sock, reinterpret_cast<char*>(buffer), static_cast<int>(bufferSize), 0);
}

int SocketHelper::SendAll(SOCKET sock, const uint8_t* data, size_t size) {
    size_t sent = 0;
    while (sent < size) {
        int result = Send(sock, data + sent, size - sent);
        if (result <= 0) return result;
        sent += result;
    }
    return static_cast<int>(sent);
}

int SocketHelper::RecvAll(SOCKET sock, uint8_t* buffer, size_t size) {
    size_t received = 0;
    while (received < size) {
        int result = Recv(sock, buffer + received, size - received);
        if (result <= 0) return result;
        received += result;
    }
    return static_cast<int>(received);
}

SOCKET SocketHelper::CreateTcpSocketIPv6() {
    return socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
}

SOCKET SocketHelper::CreateUdpSocketIPv6() {
    return socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
}

bool SocketHelper::ConnectIPv6(SOCKET sock, const std::string& ip, uint16_t port, int timeoutMs) {
    sockaddr_in6 addr = {};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    inet_pton(AF_INET6, ip.c_str(), &addr.sin6_addr);

    SetNonBlocking(sock, true);

    int result = connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if (result == SOCKET_ERROR) {
        if (WSAGetLastError() != WSAEWOULDBLOCK) {
            return false;
        }

        fd_set writeSet;
        FD_ZERO(&writeSet);
        FD_SET(sock, &writeSet);

        timeval timeout;
        timeout.tv_sec = timeoutMs / 1000;
        timeout.tv_usec = (timeoutMs % 1000) * 1000;

        result = select(0, nullptr, &writeSet, nullptr, &timeout);
        if (result <= 0) {
            return false;
        }

        int error = 0;
        int len = sizeof(error);
        getsockopt(sock, SOL_SOCKET, SO_ERROR,
                   reinterpret_cast<char*>(&error), &len);
        if (error != 0) {
            return false;
        }
    }

    SetNonBlocking(sock, false);
    return true;
}

bool SocketHelper::BindIPv6(SOCKET sock, uint16_t port, const std::string& ip) {
    sockaddr_in6 addr = {};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    
    if (ip.empty()) {
        addr.sin6_addr = in6addr_any;
    } else {
        inet_pton(AF_INET6, ip.c_str(), &addr.sin6_addr);
    }

    return bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0;
}

std::string SocketHelper::GetLocalIP() {
    char hostname[256] = {0};
    gethostname(hostname, sizeof(hostname));

    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* info = nullptr;
    if (getaddrinfo(hostname, nullptr, &hints, &info) == 0) {
        char ip[INET_ADDRSTRLEN] = {0};
        getnameinfo(info->ai_addr, info->ai_addrlen, ip, sizeof(ip),
                    nullptr, 0, NI_NUMERICHOST);
        freeaddrinfo(info);
        return ip;
    }

    return "127.0.0.1";
}

std::string SocketHelper::GetLocalIPv6() {
    char hostname[256] = {0};
    gethostname(hostname, sizeof(hostname));

    addrinfo hints = {};
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* info = nullptr;
    if (getaddrinfo(hostname, nullptr, &hints, &info) == 0) {
        char ip[INET6_ADDRSTRLEN] = {0};
        getnameinfo(info->ai_addr, info->ai_addrlen, ip, sizeof(ip),
                    nullptr, 0, NI_NUMERICHOST);
        freeaddrinfo(info);
        return ip;
    }

    return "::1";
}

uint16_t SocketHelper::GetAvailablePort(uint16_t startPort, uint16_t endPort) {
    for (uint16_t port = startPort; port <= endPort; ++port) {
        SOCKET testSock = CreateTcpSocket();
        if (testSock != INVALID_SOCKET) {
            if (Bind(testSock, port)) {
                CloseSocket(testSock);
                return port;
            }
            CloseSocket(testSock);
        }
    }
    return 0;
}

bool SocketHelper::IsValidSocket(SOCKET sock) {
    return sock != INVALID_SOCKET && sock != 0;
}

void SocketHelper::CloseSocket(SOCKET& sock) {
    if (IsValidSocket(sock)) {
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
}

bool SocketHelper::IsIPv6Address(const std::string& ip) {
    return ip.find(':') != std::string::npos;
}

AddressFamily SocketHelper::GetAddressFamily(const std::string& ip) {
    if (IsIPv6Address(ip)) {
        return AddressFamily::IPv6;
    }
    return AddressFamily::IPv4;
}

std::string SocketHelper::GetLastErrorMessage() {
    int error = WSAGetLastError();
    char* msg = nullptr;
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM,
                   nullptr, error, 0, reinterpret_cast<LPSTR>(&msg), 0, nullptr);
    std::string result(msg ? msg : "Unknown error");
    LocalFree(msg);
    return result;
}

} // namespace NAT
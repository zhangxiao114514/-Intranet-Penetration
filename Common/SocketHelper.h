#pragma once
#include "pch.h"

namespace NAT {

enum class AddressFamily {
    IPv4,
    IPv6,
    Any
};

class SocketHelper {
public:
    // 初始化Winsock
    static bool Initialize();
    static void Cleanup();

    // 创建socket
    static SOCKET CreateTcpSocket(AddressFamily family = AddressFamily::IPv4);
    static SOCKET CreateUdpSocket(AddressFamily family = AddressFamily::IPv4);

    // 设置socket选项
    static bool SetNonBlocking(SOCKET sock, bool nonBlocking = true);
    static bool SetReuseAddr(SOCKET sock);
    static bool SetKeepAlive(SOCKET sock, int interval = 10);
    static bool SetDualStack(SOCKET sock, bool enable = true);

    // 连接相关
    static bool Connect(SOCKET sock, const std::string& ip, uint16_t port, int timeoutMs = 5000);
    static bool Bind(SOCKET sock, uint16_t port, const std::string& ip = "");
    static bool Listen(SOCKET sock, int backlog = SOMAXCONN);

    // 数据收发
    static int Send(SOCKET sock, const uint8_t* data, size_t size);
    static int Recv(SOCKET sock, uint8_t* buffer, size_t bufferSize);
    static int SendAll(SOCKET sock, const uint8_t* data, size_t size);
    static int RecvAll(SOCKET sock, uint8_t* buffer, size_t bufferSize);

    // IPv6相关
    static SOCKET CreateTcpSocketIPv6();
    static SOCKET CreateUdpSocketIPv6();
    static bool ConnectIPv6(SOCKET sock, const std::string& ip, uint16_t port, int timeoutMs = 5000);
    static bool BindIPv6(SOCKET sock, uint16_t port, const std::string& ip = "");

    // 工具函数
    static std::string GetLocalIP();
    static std::string GetLocalIPv6();
    static uint16_t GetAvailablePort(uint16_t startPort = 10000, uint16_t endPort = 60000);
    static bool IsValidSocket(SOCKET sock);
    static void CloseSocket(SOCKET& sock);
    static bool IsIPv6Address(const std::string& ip);
    static AddressFamily GetAddressFamily(const std::string& ip);

    // 错误处理
    static std::string GetLastErrorMessage();
};

} // namespace NAT
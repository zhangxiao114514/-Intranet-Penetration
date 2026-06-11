#include "pch.h"
#include "TcpHolePuncher.h"
#include "SocketHelper.h"

namespace NAT {

TcpHolePuncher::TcpHolePuncher() : m_family(AddressFamily::IPv4) {}

TcpHolePuncher::~TcpHolePuncher() {}

bool TcpHolePuncher::Initialize(AddressFamily family) {
    m_family = family;
    return true;
}

bool TcpHolePuncher::CreatePassiveSocket(SOCKET& sock, uint16_t localPort) {
    sock = SocketHelper::CreateTcpSocket(m_family);
    if (sock == INVALID_SOCKET) {
        return false;
    }
    
    SocketHelper::SetReuseAddr(sock);
    
    if (m_family == AddressFamily::IPv6) {
        if (!SocketHelper::BindIPv6(sock, localPort)) {
            SocketHelper::CloseSocket(sock);
            return false;
        }
    } else {
        if (!SocketHelper::Bind(sock, localPort)) {
            SocketHelper::CloseSocket(sock);
            return false;
        }
    }
    
    return SocketHelper::Listen(sock, 1);
}

bool TcpHolePuncher::ActiveConnectAttempt(SOCKET sock, const std::string& targetIp, uint16_t targetPort) {
    return SocketHelper::Connect(sock, targetIp, targetPort, 1000);
}

bool TcpHolePuncher::WaitForConnection(SOCKET listenSock, SOCKET& outSock,
                                       std::string& remoteIp, uint16_t& remotePort,
                                       int timeoutMs) {
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(listenSock, &readSet);
    
    timeval timeout;
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    
    int result = select(0, &readSet, nullptr, nullptr, &timeout);
    if (result <= 0) {
        return false;
    }
    
    if (m_family == AddressFamily::IPv6) {
        sockaddr_in6 clientAddr = {};
        int clientLen = sizeof(clientAddr);
        
        outSock = accept(listenSock, reinterpret_cast<sockaddr*>(&clientAddr), &clientLen);
        if (outSock == INVALID_SOCKET) {
            return false;
        }
        
        char ipStr[INET6_ADDRSTRLEN] = {0};
        inet_ntop(AF_INET6, &clientAddr.sin6_addr, ipStr, sizeof(ipStr));
        remoteIp = ipStr;
        remotePort = ntohs(clientAddr.sin6_port);
    } else {
        sockaddr_in clientAddr = {};
        int clientLen = sizeof(clientAddr);
        
        outSock = accept(listenSock, reinterpret_cast<sockaddr*>(&clientAddr), &clientLen);
        if (outSock == INVALID_SOCKET) {
            return false;
        }
        
        char ipStr[INET_ADDRSTRLEN] = {0};
        inet_ntop(AF_INET, &clientAddr.sin_addr, ipStr, sizeof(ipStr));
        remoteIp = ipStr;
        remotePort = ntohs(clientAddr.sin_port);
    }
    
    return true;
}

bool TcpHolePuncher::IsConnectionEstablished(SOCKET sock, int timeoutMs) {
    fd_set writeSet;
    FD_ZERO(&writeSet);
    FD_SET(sock, &writeSet);
    
    timeval timeout;
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    
    int result = select(0, nullptr, &writeSet, nullptr, &timeout);
    if (result <= 0) {
        return false;
    }
    
    int error = 0;
    int len = sizeof(error);
    getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &len);
    return error == 0;
}

bool TcpHolePuncher::CreateHole(const std::string& targetPublicIp, uint16_t targetPublicPort,
                                 const std::string& targetLocalIp, uint16_t targetLocalPort,
                                 SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                                 int timeoutMs) {
    SOCKET listenSock = INVALID_SOCKET;
    SOCKET connectSock = INVALID_SOCKET;
    
    uint16_t localPort = SocketHelper::GetAvailablePort(10000, 60000);
    if (localPort == 0) {
        return false;
    }
    
    if (!CreatePassiveSocket(listenSock, localPort)) {
        return false;
    }
    
    connectSock = SocketHelper::CreateTcpSocket(m_family);
    if (connectSock == INVALID_SOCKET) {
        SocketHelper::CloseSocket(listenSock);
        return false;
    }
    
    SocketHelper::SetNonBlocking(connectSock, true);
    
    bool connectInProgress = false;
    
    if (SocketHelper::IsIPv6Address(targetPublicIp)) {
        sockaddr_in6 addr = {};
        addr.sin6_family = AF_INET6;
        addr.sin6_port = htons(targetPublicPort);
        inet_pton(AF_INET6, targetPublicIp.c_str(), &addr.sin6_addr);
        connect(connectSock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    } else {
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(targetPublicPort);
        inet_pton(AF_INET, targetPublicIp.c_str(), &addr.sin_addr);
        connect(connectSock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    }
    
    int lastError = WSAGetLastError();
    if (lastError == WSAEWOULDBLOCK) {
        connectInProgress = true;
    }
    
    uint64_t startTime = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    
    while (true) {
        uint64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        
        if (now - startTime >= timeoutMs) {
            break;
        }
        
        fd_set readSet, writeSet;
        FD_ZERO(&readSet);
        FD_ZERO(&writeSet);
        
        if (listenSock != INVALID_SOCKET) {
            FD_SET(listenSock, &readSet);
        }
        if (connectInProgress && connectSock != INVALID_SOCKET) {
            FD_SET(connectSock, &writeSet);
        }
        
        timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;
        
        int result = select(0, &readSet, &writeSet, nullptr, &timeout);
        if (result <= 0) {
            continue;
        }
        
        if (listenSock != INVALID_SOCKET && FD_ISSET(listenSock, &readSet)) {
            std::string ip;
            uint16_t port;
            SOCKET newSock;
            
            if (WaitForConnection(listenSock, newSock, ip, port, 100)) {
                SocketHelper::CloseSocket(listenSock);
                SocketHelper::CloseSocket(connectSock);
                
                outSocket = newSock;
                outRemoteIp = ip;
                outRemotePort = port;
                return true;
            }
        }
        
        if (connectInProgress && connectSock != INVALID_SOCKET && FD_ISSET(connectSock, &writeSet)) {
            int error = 0;
            int len = sizeof(error);
            getsockopt(connectSock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &len);
            
            if (error == 0) {
                SocketHelper::CloseSocket(listenSock);
                
                outSocket = connectSock;
                outRemoteIp = targetPublicIp;
                outRemotePort = targetPublicPort;
                return true;
            }
            
            connectInProgress = false;
        }
    }
    
    SocketHelper::CloseSocket(listenSock);
    SocketHelper::CloseSocket(connectSock);
    return false;
}

bool TcpHolePuncher::TryDirectConnect(const std::string& targetIp, uint16_t targetPort,
                                       SOCKET& outSocket, int timeoutMs) {
    outSocket = SocketHelper::CreateTcpSocket(SocketHelper::GetAddressFamily(targetIp));
    if (outSocket == INVALID_SOCKET) {
        return false;
    }
    
    bool success = SocketHelper::Connect(outSocket, targetIp, targetPort, timeoutMs);
    if (!success) {
        SocketHelper::CloseSocket(outSocket);
        return false;
    }
    
    return true;
}

} // namespace NAT
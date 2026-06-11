#include "pch.h"
#include "HolePuncher.h"
#include "SocketHelper.h"
#include <iphlpapi.h>

namespace NAT {

HolePuncher::HolePuncher() : m_punchSocket(INVALID_SOCKET) {}

HolePuncher::~HolePuncher() {
    if (m_punchSocket != INVALID_SOCKET) {
        SocketHelper::CloseSocket(m_punchSocket);
    }
}

bool HolePuncher::Initialize(const std::string& stunServer, uint16_t stunPort) {
    return m_stunClient.SetServer(stunServer, stunPort);
}

bool HolePuncher::DiscoverLocalAddress() {
    char hostname[256] = {0};
    if (gethostname(hostname, sizeof(hostname)) != 0) {
        return false;
    }

    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    addrinfo* info = nullptr;
    if (getaddrinfo(hostname, nullptr, &hints, &info) != 0) {
        return false;
    }

    for (addrinfo* p = info; p != nullptr; p = p->ai_next) {
        if (p->ai_family == AF_INET) {
            char ip[INET_ADDRSTRLEN] = {0};
            getnameinfo(p->ai_addr, p->ai_addrlen, ip, sizeof(ip), nullptr, 0, NI_NUMERICHOST);
            m_localPeer.localIp = ip;
            break;
        }
    }

    freeaddrinfo(info);
    
    m_localPeer.localPort = SocketHelper::GetAvailablePort(10000, 60000);
    
    return !m_localPeer.localIp.empty() && m_localPeer.localPort > 0;
}

bool HolePuncher::DiscoverPublicAddress() {
    StunAddress addr = m_stunClient.GetPublicAddress(3000);
    if (addr.ip.empty() || addr.port == 0) {
        return false;
    }
    
    m_localPeer.publicIp = addr.ip;
    m_localPeer.publicPort = addr.port;
    
    m_localPeer.natType = m_stunClient.DetectNATType(5000);
    
    return true;
}

NATType HolePuncher::GetNATType() const {
    return m_localPeer.natType;
}

bool HolePuncher::IsPrivateIP(const std::string& ip) {
    uint32_t addr = inet_addr(ip.c_str());
    if (addr == INADDR_NONE) {
        return false;
    }

    uint8_t* bytes = reinterpret_cast<uint8_t*>(&addr);
    
    if (bytes[3] == 10) {
        return true;
    }
    
    if (bytes[3] == 172 && (bytes[2] >= 16 && bytes[2] <= 31)) {
        return true;
    }
    
    if (bytes[3] == 192 && bytes[2] == 168) {
        return true;
    }
    
    if (bytes[3] == 127) {
        return true;
    }
    
    return false;
}

bool HolePuncher::SendPunchPackets(SOCKET sock, const std::string& targetIp, uint16_t targetPort,
                                   int count, int intervalMs) {
    sockaddr_in targetAddr = {};
    targetAddr.sin_family = AF_INET;
    targetAddr.sin_port = htons(targetPort);
    inet_pton(AF_INET, targetIp.c_str(), &targetAddr.sin_addr);

    const uint8_t punchData[] = {0x00, 0x00, 0x00, 0x00};
    
    for (int i = 0; i < count; ++i) {
        int result = sendto(sock, reinterpret_cast<const char*>(punchData), sizeof(punchData), 0,
                           reinterpret_cast<const sockaddr*>(&targetAddr), sizeof(targetAddr));
        if (result <= 0) {
            return false;
        }
        
        if (i < count - 1) {
            Sleep(intervalMs);
        }
    }
    
    return true;
}

bool HolePuncher::WaitForResponse(SOCKET sock, std::string& remoteIp, uint16_t& remotePort,
                                  int timeoutMs) {
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(sock, &readSet);

    timeval timeout;
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;

    int result = select(static_cast<int>(sock + 1), &readSet, nullptr, nullptr, &timeout);
    if (result <= 0) {
        return false;
    }

    uint8_t buffer[256];
    sockaddr_in fromAddr = {};
    int fromLen = sizeof(fromAddr);

    result = recvfrom(sock, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                      reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);
    if (result <= 0) {
        return false;
    }

    char ipStr[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &fromAddr.sin_addr, ipStr, sizeof(ipStr));
    remoteIp = ipStr;
    remotePort = ntohs(fromAddr.sin_port);

    return true;
}

bool HolePuncher::HandleConeNAT(const std::string& targetPublicIp, uint16_t targetPublicPort,
                                SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                                int timeoutMs) {
    SOCKET sock = SocketHelper::CreateUdpSocket();
    if (sock == INVALID_SOCKET) {
        return false;
    }

    if (!SocketHelper::Bind(sock, m_localPeer.localPort)) {
        SocketHelper::CloseSocket(sock);
        return false;
    }

    SocketHelper::SetNonBlocking(sock, false);

    std::thread punchThread([&]() {
        SendPunchPackets(sock, targetPublicIp, targetPublicPort, 10, 100);
    });
    punchThread.detach();

    bool success = WaitForResponse(sock, outRemoteIp, outRemotePort, timeoutMs);

    if (success) {
        outSocket = sock;
    } else {
        SocketHelper::CloseSocket(sock);
    }

    return success;
}

bool HolePuncher::HandleSymmetricNAT(const std::string& targetPublicIp, uint16_t targetPublicPort,
                                     SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                                     int timeoutMs) {
    SOCKET sock = SocketHelper::CreateUdpSocket();
    if (sock == INVALID_SOCKET) {
        return false;
    }

    if (!SocketHelper::Bind(sock, m_localPeer.localPort)) {
        SocketHelper::CloseSocket(sock);
        return false;
    }

    SocketHelper::SetNonBlocking(sock, false);

    std::thread punchThread([&]() {
        for (int i = 0; i < 20; ++i) {
            SendPunchPackets(sock, targetPublicIp, targetPublicPort, 3, 50);
            Sleep(200);
        }
    });
    punchThread.detach();

    bool success = WaitForResponse(sock, outRemoteIp, outRemotePort, timeoutMs);

    if (success) {
        outSocket = sock;
    } else {
        SocketHelper::CloseSocket(sock);
    }

    return success;
}

bool HolePuncher::CreateHole(const std::string& targetPublicIp, uint16_t targetPublicPort,
                             SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                             int timeoutMs) {
    if (IsPrivateIP(targetPublicIp)) {
        SOCKET sock = SocketHelper::CreateUdpSocket();
        if (sock == INVALID_SOCKET) {
            return false;
        }

        if (!SocketHelper::Bind(sock, m_localPeer.localPort)) {
            SocketHelper::CloseSocket(sock);
            return false;
        }

        if (TryDirectConnect(sock, targetPublicIp, targetPublicPort, timeoutMs)) {
            outSocket = sock;
            outRemoteIp = targetPublicIp;
            outRemotePort = targetPublicPort;
            return true;
        }

        SocketHelper::CloseSocket(sock);
        return false;
    }

    if (m_localPeer.natType == NATType::Symmetric) {
        return HandleSymmetricNAT(targetPublicIp, targetPublicPort, 
                                  outSocket, outRemoteIp, outRemotePort, timeoutMs);
    } else {
        return HandleConeNAT(targetPublicIp, targetPublicPort,
                             outSocket, outRemoteIp, outRemotePort, timeoutMs);
    }
}

bool HolePuncher::TryDirectConnect(SOCKET sock, const std::string& targetIp, uint16_t targetPort,
                                   int timeoutMs) {
    sockaddr_in targetAddr = {};
    targetAddr.sin_family = AF_INET;
    targetAddr.sin_port = htons(targetPort);
    inet_pton(AF_INET, targetIp.c_str(), &targetAddr.sin_addr);

    const uint8_t testData[] = {0xAA, 0xBB, 0xCC, 0xDD};
    
    int result = sendto(sock, reinterpret_cast<const char*>(testData), sizeof(testData), 0,
                       reinterpret_cast<const sockaddr*>(&targetAddr), sizeof(targetAddr));
    if (result <= 0) {
        return false;
    }

    return WaitForResponse(sock, targetIp, targetPort, timeoutMs);
}

} // namespace NAT
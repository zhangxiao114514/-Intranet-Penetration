#pragma once
#include "pch.h"
#include "StunClient.h"

namespace NAT {

struct PeerInfo {
    std::string localIp;
    uint16_t localPort;
    std::string publicIp;
    uint16_t publicPort;
    NATType natType;
};

class HolePuncher {
public:
    HolePuncher();
    ~HolePuncher();
    
    bool Initialize(const std::string& stunServer, uint16_t stunPort);
    bool DiscoverLocalAddress();
    bool DiscoverPublicAddress();
    NATType GetNATType() const;
    
    bool CreateHole(const std::string& targetPublicIp, uint16_t targetPublicPort,
                    SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                    int timeoutMs = 5000);
    
    bool TryDirectConnect(SOCKET sock, const std::string& targetIp, uint16_t targetPort,
                          int timeoutMs = 2000);
    
    static bool IsPrivateIP(const std::string& ip);
    
private:
    StunClient m_stunClient;
    PeerInfo m_localPeer;
    SOCKET m_punchSocket;
    
    bool SendPunchPackets(SOCKET sock, const std::string& targetIp, uint16_t targetPort,
                          int count, int intervalMs);
    bool WaitForResponse(SOCKET sock, std::string& remoteIp, uint16_t& remotePort,
                         int timeoutMs);
    bool HandleSymmetricNAT(const std::string& targetPublicIp, uint16_t targetPublicPort,
                            SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                            int timeoutMs);
    bool HandleConeNAT(const std::string& targetPublicIp, uint16_t targetPublicPort,
                       SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                       int timeoutMs);
};

} // namespace NAT
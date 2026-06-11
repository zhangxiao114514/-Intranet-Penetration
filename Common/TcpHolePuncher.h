#pragma once
#include "pch.h"
#include "SocketHelper.h"

namespace NAT {

class TcpHolePuncher {
public:
    TcpHolePuncher();
    ~TcpHolePuncher();
    
    bool Initialize(AddressFamily family = AddressFamily::IPv4);
    
    bool CreateHole(const std::string& targetPublicIp, uint16_t targetPublicPort,
                    const std::string& targetLocalIp, uint16_t targetLocalPort,
                    SOCKET& outSocket, std::string& outRemoteIp, uint16_t& outRemotePort,
                    int timeoutMs = 5000);
    
    bool TryDirectConnect(const std::string& targetIp, uint16_t targetPort,
                          SOCKET& outSocket, int timeoutMs = 2000);
    
private:
    AddressFamily m_family;
    
    bool CreatePassiveSocket(SOCKET& sock, uint16_t localPort);
    bool ActiveConnectAttempt(SOCKET sock, const std::string& targetIp, uint16_t targetPort);
    bool WaitForConnection(SOCKET listenSock, SOCKET& outSock, 
                          std::string& remoteIp, uint16_t& remotePort,
                          int timeoutMs);
    bool IsConnectionEstablished(SOCKET sock, int timeoutMs);
};

} // namespace NAT
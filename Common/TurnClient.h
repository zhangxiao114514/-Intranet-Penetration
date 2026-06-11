#pragma once
#include "pch.h"
#include "StunClient.h"

namespace NAT {

enum class TurnMessageType {
    AllocateRequest = 0x0003,
    AllocateResponse = 0x0103,
    CreatePermissionRequest = 0x0008,
    CreatePermissionResponse = 0x0108,
    ChannelBindRequest = 0x0009,
    ChannelBindResponse = 0x0109,
    RefreshRequest = 0x0004,
    RefreshResponse = 0x0104,
    SendRequest = 0x0006,
    SendResponse = 0x0106,
    DataIndication = 0x0115
};

struct TurnRelayAddress {
    std::string ip;
    uint16_t port;
};

struct TurnPeerAddress {
    std::string ip;
    uint16_t port;
};

class TurnClient {
public:
    TurnClient();
    ~TurnClient();
    
    bool SetServer(const std::string& server, uint16_t port);
    bool SetCredentials(const std::string& username, const std::string& password);
    
    bool Allocate(int lifetime = 600);
    bool CreatePermission(const std::string& peerIp, uint16_t peerPort);
    bool ChannelBind(uint16_t channelNumber, const std::string& peerIp, uint16_t peerPort);
    bool Refresh(int lifetime = 600);
    
    int SendRelayData(const std::string& peerIp, uint16_t peerPort, 
                      const uint8_t* data, size_t size);
    int RecvRelayData(std::string& peerIp, uint16_t& peerPort,
                      uint8_t* buffer, size_t bufferSize);
    
    TurnRelayAddress GetRelayAddress() const;
    bool IsConnected() const;
    
    void Close();
    
private:
    std::string m_server;
    uint16_t m_serverPort;
    std::string m_username;
    std::string m_password;
    
    SOCKET m_controlSocket;
    SOCKET m_dataSocket;
    TurnRelayAddress m_relayAddr;
    bool m_connected;
    
    std::vector<uint8_t> BuildRequest(TurnMessageType type, 
                                      const std::vector<StunAttribute>& attrs);
    bool SendRequest(const std::vector<uint8_t>& request, 
                     std::vector<uint8_t>& response, int timeoutMs);
    bool ParseAllocateResponse(const std::vector<uint8_t>& response);
    bool ParseSuccessResponse(const std::vector<uint8_t>& response);
    
    std::vector<uint8_t> CreateXorRelayedAddressAttr(const std::string& ip, uint16_t port);
    std::vector<uint8_t> CreateRequestedAddressFamilyAttr();
    std::vector<uint8_t> CreatePeerAddressAttr(const std::string& ip, uint16_t port);
    std::vector<uint8_t> CreateChannelNumberAttr(uint16_t channelNumber);
    std::vector<uint8_t> CreateLifetimeAttr(int lifetime);
    
    void GenerateNonce(std::string& nonce);
    void GenerateRealm(std::string& realm);
};

} // namespace NAT
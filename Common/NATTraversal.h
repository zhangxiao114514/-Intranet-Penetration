#pragma once
#include "pch.h"
#include "StunClient.h"
#include "TurnClient.h"
#include "HolePuncher.h"
#include "TcpHolePuncher.h"
#include "ConnectionManager.h"
#include "CryptoHelper.h"

namespace NAT {

enum class TransportProtocol {
    UDP,
    TCP
};

struct NATTraversalConfig {
    std::string stunServer = "stun.l.google.com";
    uint16_t stunPort = 19302;
    
    std::string turnServer;
    uint16_t turnPort = 3478;
    std::string turnUsername;
    std::string turnPassword;
    
    ConnectionConfig connectionConfig;
    
    TransportProtocol transportProtocol = TransportProtocol::UDP;
    
    bool enableEncryption = false;
    std::string encryptionKey;
    CryptoHelper::EncryptionMode encryptionMode = CryptoHelper::EncryptionMode::AES_256_CBC;
};

class NATTraversal {
public:
    using ConnectionCallback = std::function<void(ConnectionState state, ConnectionMode mode, const std::string& reason)>;
    using DataReceivedCallback = std::function<void(const uint8_t* data, size_t size, const std::string& fromIp, uint16_t fromPort)>;
    
    NATTraversal();
    ~NATTraversal();
    
    bool Initialize(const NATTraversalConfig& config);
    
    bool DiscoverNetworkInfo();
    NATType GetNATType() const;
    StunAddress GetPublicAddress() const;
    
    bool ConnectToPeer(const std::string& peerPublicIp, uint16_t peerPublicPort);
    bool ConnectToPeer(const std::string& peerPublicIp, uint16_t peerPublicPort, 
                       const std::string& peerLocalIp, uint16_t peerLocalPort);
    void Disconnect();
    
    int SendData(const uint8_t* data, size_t size);
    int SendDataEncrypted(const uint8_t* data, size_t size);
    
    ConnectionState GetConnectionState() const;
    ConnectionMode GetConnectionMode() const;
    TransportProtocol GetTransportProtocol() const;
    
    bool SetEncryptionKey(const std::string& key);
    void EnableEncryption(bool enable);
    
    void SetCallbacks(ConnectionCallback connectionCallback, DataReceivedCallback dataCallback);
    
private:
    NATTraversalConfig m_config;
    ConnectionCallback m_connectionCallback;
    DataReceivedCallback m_dataCallback;
    
    StunClient m_stunClient;
    TurnClient m_turnClient;
    HolePuncher m_udpHolePuncher;
    TcpHolePuncher m_tcpHolePuncher;
    ConnectionManager m_connectionManager;
    CryptoHelper m_cryptoHelper;
    
    SOCKET m_p2pSocket;
    NATType m_natType;
    StunAddress m_publicAddress;
    
    std::vector<uint8_t> m_encryptionKey;
    std::vector<uint8_t> m_currentIV;
    
    std::atomic<bool> m_initialized;
    std::atomic<bool> m_encryptionEnabled;
    
    void OnConnectionStateChanged(ConnectionState state, const std::string& reason);
    void OnDataReceived(const uint8_t* data, size_t size, const std::string& fromIp, uint16_t fromPort);
    void OnDataReceivedEncrypted(const uint8_t* data, size_t size, const std::string& fromIp, uint16_t fromPort);
    
    bool TryUDPConnection(const std::string& peerPublicIp, uint16_t peerPublicPort);
    bool TryTCPConnection(const std::string& peerPublicIp, uint16_t peerPublicPort,
                          const std::string& peerLocalIp, uint16_t peerLocalPort);
    bool TryRelayConnection(const std::string& peerPublicIp, uint16_t peerPublicPort);
    
    bool EncryptData(const uint8_t* plaintext, size_t plaintextSize, std::vector<uint8_t>& ciphertext);
    bool DecryptData(const uint8_t* ciphertext, size_t ciphertextSize, std::vector<uint8_t>& plaintext);
};

} // namespace NAT
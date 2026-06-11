#include "pch.h"
#include "NATTraversal.h"
#include "SocketHelper.h"

namespace NAT {

NATTraversal::NATTraversal() 
    : m_p2pSocket(INVALID_SOCKET), m_natType(NATType::Unknown),
      m_initialized(false), m_encryptionEnabled(false) {}

NATTraversal::~NATTraversal() {
    Disconnect();
}

bool NATTraversal::Initialize(const NATTraversalConfig& config) {
    m_config = config;
    
    m_stunClient.SetServer(config.stunServer, config.stunPort);
    
    if (!config.turnServer.empty()) {
        m_turnClient.SetServer(config.turnServer, config.turnPort);
        m_turnClient.SetCredentials(config.turnUsername, config.turnPassword);
    }
    
    m_udpHolePuncher.Initialize(config.stunServer, config.stunPort);
    m_tcpHolePuncher.Initialize();
    
    m_connectionManager.SetConfig(config.connectionConfig);
    m_connectionManager.SetCallbacks(
        std::bind(&NATTraversal::OnConnectionStateChanged, this, std::placeholders::_1, std::placeholders::_2),
        std::bind(&NATTraversal::OnDataReceived, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4)
    );
    
    if (config.enableEncryption && !config.encryptionKey.empty()) {
        SetEncryptionKey(config.encryptionKey);
        m_encryptionEnabled = true;
    }
    
    m_initialized = true;
    return true;
}

bool NATTraversal::DiscoverNetworkInfo() {
    if (!m_initialized) {
        return false;
    }
    
    if (!m_udpHolePuncher.DiscoverLocalAddress()) {
        return false;
    }
    
    if (!m_udpHolePuncher.DiscoverPublicAddress()) {
        return false;
    }
    
    m_natType = m_udpHolePuncher.GetNATType();
    
    StunAddress addr = m_stunClient.GetPublicAddress();
    m_publicAddress = addr;
    
    return true;
}

NATType NATTraversal::GetNATType() const {
    return m_natType;
}

StunAddress NATTraversal::GetPublicAddress() const {
    return m_publicAddress;
}

TransportProtocol NATTraversal::GetTransportProtocol() const {
    return m_config.transportProtocol;
}

bool NATTraversal::SetEncryptionKey(const std::string& key) {
    m_encryptionKey.clear();
    m_encryptionKey.resize(key.size());
    std::copy(key.begin(), key.end(), m_encryptionKey.begin());
    return true;
}

void NATTraversal::EnableEncryption(bool enable) {
    m_encryptionEnabled = enable;
}

void NATTraversal::SetCallbacks(ConnectionCallback connectionCallback, DataReceivedCallback dataCallback) {
    m_connectionCallback = connectionCallback;
    m_dataCallback = dataCallback;
}

void NATTraversal::OnConnectionStateChanged(ConnectionState state, const std::string& reason) {
    if (m_connectionCallback) {
        m_connectionCallback(state, m_connectionManager.GetMode(), reason);
    }
}

void NATTraversal::OnDataReceived(const uint8_t* data, size_t size, const std::string& fromIp, uint16_t fromPort) {
    if (m_encryptionEnabled && !m_encryptionKey.empty()) {
        OnDataReceivedEncrypted(data, size, fromIp, fromPort);
    } else {
        if (m_dataCallback) {
            m_dataCallback(data, size, fromIp, fromPort);
        }
    }
}

void NATTraversal::OnDataReceivedEncrypted(const uint8_t* data, size_t size, const std::string& fromIp, uint16_t fromPort) {
    std::vector<uint8_t> plaintext;
    if (DecryptData(data, size, plaintext)) {
        if (m_dataCallback) {
            m_dataCallback(plaintext.data(), plaintext.size(), fromIp, fromPort);
        }
    }
}

bool NATTraversal::EncryptData(const uint8_t* plaintext, size_t plaintextSize, std::vector<uint8_t>& ciphertext) {
    if (m_encryptionKey.empty()) {
        return false;
    }
    
    m_currentIV.resize(16);
    CryptoHelper::GenerateRandomBytes(m_currentIV.data(), m_currentIV.size());
    
    std::vector<uint8_t> key(m_encryptionKey);
    if (key.size() < 32) {
        key.resize(32, 0);
    }
    
    return m_cryptoHelper.Encrypt(plaintext, plaintextSize, key.data(), key.size(), 
                                  m_currentIV.data(), m_currentIV.size(), ciphertext,
                                  m_config.encryptionMode);
}

bool NATTraversal::DecryptData(const uint8_t* ciphertext, size_t ciphertextSize, std::vector<uint8_t>& plaintext) {
    if (m_encryptionKey.empty() || ciphertextSize < 16) {
        return false;
    }
    
    std::vector<uint8_t> iv(16);
    std::memcpy(iv.data(), ciphertext, 16);
    
    std::vector<uint8_t> key(m_encryptionKey);
    if (key.size() < 32) {
        key.resize(32, 0);
    }
    
    return m_cryptoHelper.Decrypt(ciphertext + 16, ciphertextSize - 16, key.data(), key.size(),
                                  iv.data(), iv.size(), plaintext, m_config.encryptionMode);
}

bool NATTraversal::TryUDPConnection(const std::string& peerPublicIp, uint16_t peerPublicPort) {
    std::string remoteIp;
    uint16_t remotePort;
    
    if (!m_udpHolePuncher.CreateHole(peerPublicIp, peerPublicPort, m_p2pSocket, remoteIp, remotePort, 5000)) {
        return false;
    }
    
    m_connectionManager.SetMode(ConnectionMode::P2P);
    if (m_connectionManager.StartConnection(m_p2pSocket, remoteIp, remotePort)) {
        if (m_connectionCallback) {
            m_connectionCallback(ConnectionState::Connected, ConnectionMode::P2P, "UDP P2P connection established");
        }
        return true;
    }
    
    SocketHelper::CloseSocket(m_p2pSocket);
    m_p2pSocket = INVALID_SOCKET;
    return false;
}

bool NATTraversal::TryTCPConnection(const std::string& peerPublicIp, uint16_t peerPublicPort,
                                    const std::string& peerLocalIp, uint16_t peerLocalPort) {
    std::string remoteIp;
    uint16_t remotePort;
    
    bool isIPv6 = SocketHelper::IsIPv6Address(peerPublicIp);
    
    if (!m_tcpHolePuncher.CreateHole(peerPublicIp, peerPublicPort, 
                                      peerLocalIp, peerLocalPort,
                                      m_p2pSocket, remoteIp, remotePort, 5000)) {
        return false;
    }
    
    m_connectionManager.SetMode(ConnectionMode::P2P);
    if (m_connectionManager.StartConnection(m_p2pSocket, remoteIp, remotePort)) {
        if (m_connectionCallback) {
            m_connectionCallback(ConnectionState::Connected, ConnectionMode::P2P, "TCP P2P connection established");
        }
        return true;
    }
    
    SocketHelper::CloseSocket(m_p2pSocket);
    m_p2pSocket = INVALID_SOCKET;
    return false;
}

bool NATTraversal::TryRelayConnection(const std::string& peerPublicIp, uint16_t peerPublicPort) {
    if (m_config.turnServer.empty()) {
        return false;
    }
    
    if (!m_turnClient.Allocate()) {
        return false;
    }
    
    TurnRelayAddress relayAddr = m_turnClient.GetRelayAddress();
    
    if (!m_turnClient.CreatePermission(peerPublicIp, peerPublicPort)) {
        m_turnClient.Close();
        return false;
    }
    
    m_connectionManager.SetMode(ConnectionMode::Relay);
    
    SOCKET relaySocket = m_config.transportProtocol == TransportProtocol::TCP 
        ? SocketHelper::CreateTcpSocket() 
        : SocketHelper::CreateUdpSocket();
    
    if (relaySocket == INVALID_SOCKET) {
        m_turnClient.Close();
        return false;
    }
    
    if (m_connectionManager.StartConnection(relaySocket, m_config.turnServer, m_config.turnPort)) {
        if (m_connectionCallback) {
            m_connectionCallback(ConnectionState::Connected, ConnectionMode::Relay, "Relay connection established");
        }
        return true;
    }
    
    SocketHelper::CloseSocket(relaySocket);
    m_turnClient.Close();
    return false;
}

bool NATTraversal::ConnectToPeer(const std::string& peerPublicIp, uint16_t peerPublicPort) {
    return ConnectToPeer(peerPublicIp, peerPublicPort, "", 0);
}

bool NATTraversal::ConnectToPeer(const std::string& peerPublicIp, uint16_t peerPublicPort,
                                 const std::string& peerLocalIp, uint16_t peerLocalPort) {
    if (!m_initialized) {
        return false;
    }
    
    if (!DiscoverNetworkInfo()) {
        if (m_connectionCallback) {
            m_connectionCallback(ConnectionState::Failed, ConnectionMode::Direct, "Failed to discover network info");
        }
        return false;
    }
    
    if (m_natType == NATType::None || HolePuncher::IsPrivateIP(peerPublicIp)) {
        m_connectionManager.SetMode(ConnectionMode::Direct);
        
        SOCKET directSocket = m_config.transportProtocol == TransportProtocol::TCP 
            ? SocketHelper::CreateTcpSocket() 
            : SocketHelper::CreateUdpSocket();
        
        if (directSocket == INVALID_SOCKET) {
            return false;
        }
        
        if (m_connectionManager.StartConnection(directSocket, peerPublicIp, peerPublicPort)) {
            if (m_connectionCallback) {
                m_connectionCallback(ConnectionState::Connected, ConnectionMode::Direct, "Direct connection established");
            }
            return true;
        }
        
        SocketHelper::CloseSocket(directSocket);
        return false;
    }
    
    bool p2pSuccess = false;
    
    if (m_config.transportProtocol == TransportProtocol::UDP) {
        p2pSuccess = TryUDPConnection(peerPublicIp, peerPublicPort);
    } else {
        p2pSuccess = TryTCPConnection(peerPublicIp, peerPublicPort, peerLocalIp, peerLocalPort);
    }
    
    if (p2pSuccess) {
        return true;
    }
    
    if (!m_config.turnServer.empty()) {
        return TryRelayConnection(peerPublicIp, peerPublicPort);
    }
    
    if (m_connectionCallback) {
        m_connectionCallback(ConnectionState::Failed, ConnectionMode::Direct, "P2P failed and no TURN server configured");
    }
    
    return false;
}

void NATTraversal::Disconnect() {
    m_connectionManager.StopConnection();
    
    if (m_p2pSocket != INVALID_SOCKET) {
        SocketHelper::CloseSocket(m_p2pSocket);
        m_p2pSocket = INVALID_SOCKET;
    }
    
    m_turnClient.Close();
}

int NATTraversal::SendData(const uint8_t* data, size_t size) {
    if (m_encryptionEnabled && !m_encryptionKey.empty()) {
        return SendDataEncrypted(data, size);
    }
    
    if (m_connectionManager.GetMode() == ConnectionMode::Relay) {
        return m_turnClient.SendRelayData(m_config.turnServer, m_config.turnPort, data, size);
    }
    
    return m_connectionManager.SendData(data, size);
}

int NATTraversal::SendDataEncrypted(const uint8_t* data, size_t size) {
    std::vector<uint8_t> ciphertext;
    if (!EncryptData(data, size, ciphertext)) {
        return -1;
    }
    
    if (m_connectionManager.GetMode() == ConnectionMode::Relay) {
        return m_turnClient.SendRelayData(m_config.turnServer, m_config.turnPort, ciphertext.data(), ciphertext.size());
    }
    
    return m_connectionManager.SendData(ciphertext.data(), ciphertext.size());
}

ConnectionState NATTraversal::GetConnectionState() const {
    return m_connectionManager.GetState();
}

ConnectionMode NATTraversal::GetConnectionMode() const {
    return m_connectionManager.GetMode();
}

} // namespace NAT
#include "pch.h"
#include "TurnClient.h"
#include "SocketHelper.h"
#include <random>
#include <algorithm>

namespace NAT {

TurnClient::TurnClient() 
    : m_serverPort(0), m_controlSocket(INVALID_SOCKET), 
      m_dataSocket(INVALID_SOCKET), m_connected(false) {}

TurnClient::~TurnClient() {
    Close();
}

bool TurnClient::SetServer(const std::string& server, uint16_t port) {
    m_server = server;
    m_serverPort = port;
    return !m_server.empty() && m_serverPort > 0;
}

bool TurnClient::SetCredentials(const std::string& username, const std::string& password) {
    m_username = username;
    m_password = password;
    return true;
}

std::vector<uint8_t> TurnClient::BuildRequest(TurnMessageType type, 
                                              const std::vector<StunAttribute>& attrs) {
    StunHeader header;
    header.type = static_cast<uint16_t>(type);
    header.length = 0;
    header.magicCookie = 0x2112A442;
    
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<uint32_t> dis;
    
    for (int i = 0; i < 3; ++i) {
        uint32_t val = dis(gen);
        header.transactionId[i * 4] = static_cast<uint8_t>((val >> 24) & 0xFF);
        header.transactionId[i * 4 + 1] = static_cast<uint8_t>((val >> 16) & 0xFF);
        header.transactionId[i * 4 + 2] = static_cast<uint8_t>((val >> 8) & 0xFF);
        header.transactionId[i * 4 + 3] = static_cast<uint8_t>(val & 0xFF);
    }
    
    std::vector<uint8_t> request = header.Serialize();
    
    for (const auto& attr : attrs) {
        std::vector<uint8_t> attrData = attr.Serialize();
        request.insert(request.end(), attrData.begin(), attrData.end());
        header.length += static_cast<uint16_t>(attrData.size());
    }
    
    return request;
}

bool TurnClient::SendRequest(const std::vector<uint8_t>& request, 
                             std::vector<uint8_t>& response, int timeoutMs) {
    if (m_controlSocket == INVALID_SOCKET) return false;
    
    sockaddr_in serverAddr = {};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(m_serverPort);
    inet_pton(AF_INET, m_server.c_str(), &serverAddr.sin_addr);
    
    int result = sendto(m_controlSocket, reinterpret_cast<const char*>(request.data()),
                        static_cast<int>(request.size()), 0,
                        reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr));
    if (result <= 0) return false;
    
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(m_controlSocket, &readSet);
    
    timeval timeout;
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    
    result = select(0, &readSet, nullptr, nullptr, &timeout);
    if (result <= 0) return false;
    
    uint8_t buffer[4096];
    sockaddr_in fromAddr = {};
    int fromLen = sizeof(fromAddr);
    
    result = recvfrom(m_controlSocket, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                      reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);
    if (result <= 0) return false;
    
    response.assign(buffer, buffer + result);
    return true;
}

std::vector<uint8_t> TurnClient::CreateRequestedAddressFamilyAttr() {
    std::vector<uint8_t> value(4, 0);
    uint16_t family = 0x0001;
    value[0] = static_cast<uint8_t>((family >> 8) & 0xFF);
    value[1] = static_cast<uint8_t>(family & 0xFF);
    return value;
}

std::vector<uint8_t> TurnClient::CreateLifetimeAttr(int lifetime) {
    std::vector<uint8_t> value(4, 0);
    value[0] = static_cast<uint8_t>((lifetime >> 24) & 0xFF);
    value[1] = static_cast<uint8_t>((lifetime >> 16) & 0xFF);
    value[2] = static_cast<uint8_t>((lifetime >> 8) & 0xFF);
    value[3] = static_cast<uint8_t>(lifetime & 0xFF);
    return value;
}

bool TurnClient::ParseAllocateResponse(const std::vector<uint8_t>& response) {
    if (response.size() < 20) return false;
    
    StunHeader header;
    if (!header.Deserialize(response.data(), response.size())) return false;
    
    size_t offset = 20;
    uint16_t length = header.length;
    
    while (length > 0 && offset + 4 <= response.size()) {
        StunAttribute attr;
        if (!attr.Deserialize(response.data() + offset, response.size() - offset)) break;
        
        if (attr.type == StunAttributeType::XorMappedAddress) {
            if (attr.value.size() >= 8) {
                uint16_t family = (static_cast<uint16_t>(attr.value[0]) << 8) | attr.value[1];
                if (family == 0x0001) {
                    uint16_t port = (static_cast<uint16_t>(attr.value[2]) << 8) | attr.value[3];
                    uint32_t ip = (static_cast<uint32_t>(attr.value[4]) << 24) |
                                  (static_cast<uint32_t>(attr.value[5]) << 16) |
                                  (static_cast<uint32_t>(attr.value[6]) << 8) | attr.value[7];
                    
                    uint32_t magicCookie = 0x2112A442;
                    uint32_t id = (static_cast<uint32_t>(header.transactionId[0]) << 24) |
                                  (static_cast<uint32_t>(header.transactionId[1]) << 16) |
                                  (static_cast<uint32_t>(header.transactionId[2]) << 8) | header.transactionId[3];
                    uint16_t magicCookie16 = 0x2112;
                    uint16_t id16 = (static_cast<uint16_t>(header.transactionId[0]) << 8) | header.transactionId[1];
                    
                    port = port ^ magicCookie16 ^ id16;
                    ip = ip ^ magicCookie ^ id;
                    
                    char ipStr[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &ip, ipStr, sizeof(ipStr));
                    m_relayAddr.ip = ipStr;
                    m_relayAddr.port = port;
                }
            }
        }
        
        uint16_t attrLen = (static_cast<uint16_t>(attr.value.size() + 3) / 4) * 4;
        offset += 4 + attrLen;
        length -= 4 + attrLen;
    }
    
    return !m_relayAddr.ip.empty();
}

bool TurnClient::ParseSuccessResponse(const std::vector<uint8_t>& response) {
    if (response.size() < 20) return false;
    
    StunHeader header;
    if (!header.Deserialize(response.data(), response.size())) return false;
    
    uint16_t responseType = header.type;
    return (responseType & 0x0100) != 0;
}

bool TurnClient::Allocate(int lifetime) {
    m_controlSocket = SocketHelper::CreateUdpSocket();
    if (m_controlSocket == INVALID_SOCKET) return false;
    
    SocketHelper::SetNonBlocking(m_controlSocket, false);
    
    std::vector<StunAttribute> attrs;
    
    StunAttribute familyAttr;
    familyAttr.type = static_cast<StunAttributeType>(0x0017);
    familyAttr.value = CreateRequestedAddressFamilyAttr();
    attrs.push_back(familyAttr);
    
    StunAttribute lifetimeAttr;
    lifetimeAttr.type = static_cast<StunAttributeType>(0x000D);
    lifetimeAttr.value = CreateLifetimeAttr(lifetime);
    attrs.push_back(lifetimeAttr);
    
    std::vector<uint8_t> request = BuildRequest(TurnMessageType::AllocateRequest, attrs);
    std::vector<uint8_t> response;
    
    if (!SendRequest(request, response, 5000)) {
        Close();
        return false;
    }
    
    if (!ParseAllocateResponse(response)) {
        Close();
        return false;
    }
    
    m_connected = true;
    return true;
}

std::vector<uint8_t> TurnClient::CreatePeerAddressAttr(const std::string& ip, uint16_t port) {
    std::vector<uint8_t> value(8, 0);
    value[0] = 0x00;
    value[1] = 0x01;
    value[2] = static_cast<uint8_t>((port >> 8) & 0xFF);
    value[3] = static_cast<uint8_t>(port & 0xFF);
    
    uint32_t ipAddr = 0;
    inet_pton(AF_INET, ip.c_str(), &ipAddr);
    value[4] = static_cast<uint8_t>((ipAddr >> 24) & 0xFF);
    value[5] = static_cast<uint8_t>((ipAddr >> 16) & 0xFF);
    value[6] = static_cast<uint8_t>((ipAddr >> 8) & 0xFF);
    value[7] = static_cast<uint8_t>(ipAddr & 0xFF);
    
    return value;
}

bool TurnClient::CreatePermission(const std::string& peerIp, uint16_t peerPort) {
    if (!m_connected) return false;
    
    std::vector<StunAttribute> attrs;
    
    StunAttribute peerAttr;
    peerAttr.type = static_cast<StunAttributeType>(0x0018);
    peerAttr.value = CreatePeerAddressAttr(peerIp, peerPort);
    attrs.push_back(peerAttr);
    
    std::vector<uint8_t> request = BuildRequest(TurnMessageType::CreatePermissionRequest, attrs);
    std::vector<uint8_t> response;
    
    return SendRequest(request, response, 3000) && ParseSuccessResponse(response);
}

std::vector<uint8_t> TurnClient::CreateChannelNumberAttr(uint16_t channelNumber) {
    std::vector<uint8_t> value(4, 0);
    value[0] = static_cast<uint8_t>((channelNumber >> 8) & 0xFF);
    value[1] = static_cast<uint8_t>(channelNumber & 0xFF);
    return value;
}

bool TurnClient::ChannelBind(uint16_t channelNumber, const std::string& peerIp, uint16_t peerPort) {
    if (!m_connected) return false;
    
    std::vector<StunAttribute> attrs;
    
    StunAttribute channelAttr;
    channelAttr.type = static_cast<StunAttributeType>(0x000C);
    channelAttr.value = CreateChannelNumberAttr(channelNumber);
    attrs.push_back(channelAttr);
    
    StunAttribute peerAttr;
    peerAttr.type = static_cast<StunAttributeType>(0x0018);
    peerAttr.value = CreatePeerAddressAttr(peerIp, peerPort);
    attrs.push_back(peerAttr);
    
    std::vector<uint8_t> request = BuildRequest(TurnMessageType::ChannelBindRequest, attrs);
    std::vector<uint8_t> response;
    
    return SendRequest(request, response, 3000) && ParseSuccessResponse(response);
}

bool TurnClient::Refresh(int lifetime) {
    if (!m_connected) return false;
    
    std::vector<StunAttribute> attrs;
    
    StunAttribute lifetimeAttr;
    lifetimeAttr.type = static_cast<StunAttributeType>(0x000D);
    lifetimeAttr.value = CreateLifetimeAttr(lifetime);
    attrs.push_back(lifetimeAttr);
    
    std::vector<uint8_t> request = BuildRequest(TurnMessageType::RefreshRequest, attrs);
    std::vector<uint8_t> response;
    
    return SendRequest(request, response, 3000) && ParseSuccessResponse(response);
}

int TurnClient::SendRelayData(const std::string& peerIp, uint16_t peerPort,
                              const uint8_t* data, size_t size) {
    if (!m_connected) return -1;
    
    std::vector<StunAttribute> attrs;
    
    StunAttribute peerAttr;
    peerAttr.type = static_cast<StunAttributeType>(0x0018);
    peerAttr.value = CreatePeerAddressAttr(peerIp, peerPort);
    attrs.push_back(peerAttr);
    
    StunAttribute dataAttr;
    dataAttr.type = static_cast<StunAttributeType>(0x0019);
    dataAttr.value.assign(data, data + size);
    attrs.push_back(dataAttr);
    
    std::vector<uint8_t> request = BuildRequest(TurnMessageType::SendRequest, attrs);
    
    sockaddr_in serverAddr = {};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(m_serverPort);
    inet_pton(AF_INET, m_server.c_str(), &serverAddr.sin_addr);
    
    return sendto(m_controlSocket, reinterpret_cast<const char*>(request.data()),
                  static_cast<int>(request.size()), 0,
                  reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr));
}

int TurnClient::RecvRelayData(std::string& peerIp, uint16_t& peerPort,
                              uint8_t* buffer, size_t bufferSize) {
    if (!m_connected || m_controlSocket == INVALID_SOCKET) return -1;
    
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(m_controlSocket, &readSet);
    
    timeval timeout;
    timeout.tv_sec = 0;
    timeout.tv_usec = 100000;
    
    int result = select(0, &readSet, nullptr, nullptr, &timeout);
    if (result <= 0) return result;
    
    uint8_t rawBuffer[4096];
    sockaddr_in fromAddr = {};
    int fromLen = sizeof(fromAddr);
    
    result = recvfrom(m_controlSocket, reinterpret_cast<char*>(rawBuffer), sizeof(rawBuffer), 0,
                      reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);
    if (result <= 0) return result;
    
    std::vector<uint8_t> response(rawBuffer, rawBuffer + result);
    
    if (response.size() < 20) return -1;
    
    StunHeader header;
    if (!header.Deserialize(response.data(), response.size())) return -1;
    
    if (header.type != static_cast<uint16_t>(TurnMessageType::DataIndication)) {
        return RecvRelayData(peerIp, peerPort, buffer, bufferSize);
    }
    
    size_t offset = 20;
    uint16_t length = header.length;
    
    while (length > 0 && offset + 4 <= response.size()) {
        StunAttribute attr;
        if (!attr.Deserialize(response.data() + offset, response.size() - offset)) break;
        
        if (attr.type == static_cast<StunAttributeType>(0x0018)) {
            if (attr.value.size() >= 8) {
                uint16_t port = (static_cast<uint16_t>(attr.value[2]) << 8) | attr.value[3];
                uint32_t ip = (static_cast<uint32_t>(attr.value[4]) << 24) |
                              (static_cast<uint32_t>(attr.value[5]) << 16) |
                              (static_cast<uint32_t>(attr.value[6]) << 8) | attr.value[7];
                
                char ipStr[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &ip, ipStr, sizeof(ipStr));
                peerIp = ipStr;
                peerPort = port;
            }
        } else if (attr.type == static_cast<StunAttributeType>(0x0019)) {
            size_t copySize = std::min(attr.value.size(), bufferSize);
            std::memcpy(buffer, attr.value.data(), copySize);
            return static_cast<int>(copySize);
        }
        
        uint16_t attrLen = (static_cast<uint16_t>(attr.value.size() + 3) / 4) * 4;
        offset += 4 + attrLen;
        length -= 4 + attrLen;
    }
    
    return 0;
}

TurnRelayAddress TurnClient::GetRelayAddress() const {
    return m_relayAddr;
}

bool TurnClient::IsConnected() const {
    return m_connected;
}

void TurnClient::Close() {
    if (m_controlSocket != INVALID_SOCKET) {
        SocketHelper::CloseSocket(m_controlSocket);
    }
    if (m_dataSocket != INVALID_SOCKET) {
        SocketHelper::CloseSocket(m_dataSocket);
    }
    m_connected = false;
    m_relayAddr = {"", 0};
}

} // namespace NAT
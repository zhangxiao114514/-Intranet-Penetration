#include "pch.h"
#include "StunClient.h"
#include "SocketHelper.h"
#include <random>
#include <algorithm>

namespace NAT {

std::vector<uint8_t> StunHeader::Serialize() const {
    std::vector<uint8_t> buffer(20);
    buffer[0] = static_cast<uint8_t>((type >> 8) & 0xFF);
    buffer[1] = static_cast<uint8_t>(type & 0xFF);
    buffer[2] = static_cast<uint8_t>((length >> 8) & 0xFF);
    buffer[3] = static_cast<uint8_t>(length & 0xFF);
    buffer[4] = static_cast<uint8_t>((magicCookie >> 24) & 0xFF);
    buffer[5] = static_cast<uint8_t>((magicCookie >> 16) & 0xFF);
    buffer[6] = static_cast<uint8_t>((magicCookie >> 8) & 0xFF);
    buffer[7] = static_cast<uint8_t>(magicCookie & 0xFF);
    std::memcpy(buffer.data() + 8, transactionId, 12);
    return buffer;
}

bool StunHeader::Deserialize(const uint8_t* buffer, size_t size) {
    if (size < 20) return false;
    type = (static_cast<uint16_t>(buffer[0]) << 8) | buffer[1];
    length = (static_cast<uint16_t>(buffer[2]) << 8) | buffer[3];
    magicCookie = (static_cast<uint32_t>(buffer[4]) << 24) |
                  (static_cast<uint32_t>(buffer[5]) << 16) |
                  (static_cast<uint32_t>(buffer[6]) << 8) | buffer[7];
    std::memcpy(transactionId, buffer + 8, 12);
    return magicCookie == 0x2112A442;
}

std::vector<uint8_t> StunAttribute::Serialize() const {
    std::vector<uint8_t> buffer(4 + value.size());
    uint16_t typeNum = static_cast<uint16_t>(type);
    buffer[0] = static_cast<uint8_t>((typeNum >> 8) & 0xFF);
    buffer[1] = static_cast<uint8_t>(typeNum & 0xFF);
    uint16_t len = static_cast<uint16_t>(value.size());
    buffer[2] = static_cast<uint8_t>((len >> 8) & 0xFF);
    buffer[3] = static_cast<uint8_t>(len & 0xFF);
    std::memcpy(buffer.data() + 4, value.data(), value.size());
    return buffer;
}

bool StunAttribute::Deserialize(const uint8_t* buffer, size_t size) {
    if (size < 4) return false;
    type = static_cast<StunAttributeType>((static_cast<uint16_t>(buffer[0]) << 8) | buffer[1]);
    uint16_t len = (static_cast<uint16_t>(buffer[2]) << 8) | buffer[3];
    if (size < 4 + len) return false;
    value.resize(len);
    std::memcpy(value.data(), buffer + 4, len);
    return true;
}

StunClient::StunClient() : m_serverPort(0), m_family(AddressFamily::IPv4) {}

StunClient::~StunClient() {}

bool StunClient::SetServer(const std::string& server, uint16_t port) {
    m_server = server;
    m_serverPort = port;
    return !m_server.empty() && m_serverPort > 0;
}

bool StunClient::SetAddressFamily(AddressFamily family) {
    m_family = family;
    return true;
}

void StunClient::GenerateTransactionId(uint8_t* id) {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<uint32_t> dis;
    
    for (int i = 0; i < 3; ++i) {
        uint32_t val = dis(gen);
        id[i * 4] = static_cast<uint8_t>((val >> 24) & 0xFF);
        id[i * 4 + 1] = static_cast<uint8_t>((val >> 16) & 0xFF);
        id[i * 4 + 2] = static_cast<uint8_t>((val >> 8) & 0xFF);
        id[i * 4 + 3] = static_cast<uint8_t>(val & 0xFF);
    }
}

uint32_t StunClient::XorAddress(uint32_t address, const uint8_t* transactionId) {
    uint32_t magicCookie = 0x2112A442;
    uint32_t id = (static_cast<uint32_t>(transactionId[0]) << 24) |
                  (static_cast<uint32_t>(transactionId[1]) << 16) |
                  (static_cast<uint32_t>(transactionId[2]) << 8) | transactionId[3];
    return address ^ magicCookie ^ id;
}

uint16_t StunClient::XorPort(uint16_t port, const uint8_t* transactionId) {
    uint16_t magicCookie = 0x2112;
    uint16_t id = (static_cast<uint16_t>(transactionId[0]) << 8) | transactionId[1];
    return port ^ magicCookie ^ id;
}

bool StunClient::ParseXorMappedAddress(const std::vector<uint8_t>& message, StunAddress& addr) {
    if (message.size() < 20) return false;
    
    StunHeader header;
    if (!header.Deserialize(message.data(), message.size())) return false;
    
    size_t offset = 20;
    uint16_t length = header.length;
    
    while (length > 0 && offset + 4 <= message.size()) {
        StunAttribute attr;
        if (!attr.Deserialize(message.data() + offset, message.size() - offset)) break;
        
        if (attr.type == StunAttributeType::XorMappedAddress) {
            if (attr.value.size() >= 8) {
                uint16_t family = (static_cast<uint16_t>(attr.value[0]) << 8) | attr.value[1];
                if (family == 0x0001) {
                    uint16_t port = (static_cast<uint16_t>(attr.value[2]) << 8) | attr.value[3];
                    uint32_t ip = (static_cast<uint32_t>(attr.value[4]) << 24) |
                                  (static_cast<uint32_t>(attr.value[5]) << 16) |
                                  (static_cast<uint32_t>(attr.value[6]) << 8) | attr.value[7];
                    
                    port = XorPort(port, header.transactionId);
                    ip = XorAddress(ip, header.transactionId);
                    
                    char ipStr[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &ip, ipStr, sizeof(ipStr));
                    addr.ip = ipStr;
                    addr.port = port;
                    addr.family = AddressFamily::IPv4;
                    return true;
                }
            }
        } else if (attr.type == StunAttributeType::XorMappedAddressIPv6) {
            if (attr.value.size() >= 20) {
                uint16_t family = (static_cast<uint16_t>(attr.value[0]) << 8) | attr.value[1];
                if (family == 0x0002) {
                    uint16_t port = (static_cast<uint16_t>(attr.value[2]) << 8) | attr.value[3];
                    port = XorPort(port, header.transactionId);
                    
                    uint8_t ipBytes[16];
                    uint32_t magicCookie = 0x2112A442;
                    for (int i = 0; i < 16; ++i) {
                        uint32_t idPart = (i < 4) ? 
                            (static_cast<uint32_t>(header.transactionId[i]) << (24 - (i % 4) * 8)) : 0;
                        ipBytes[i] = attr.value[4 + i] ^ 
                            ((magicCookie >> (24 - (i % 4) * 8)) & 0xFF) ^ 
                            header.transactionId[i];
                    }
                    
                    char ipStr[INET6_ADDRSTRLEN];
                    inet_ntop(AF_INET6, ipBytes, ipStr, sizeof(ipStr));
                    addr.ip = ipStr;
                    addr.port = port;
                    addr.family = AddressFamily::IPv6;
                    return true;
                }
            }
        }
        
        uint16_t attrLen = (static_cast<uint16_t>(attr.value.size() + 3) / 4) * 4;
        offset += 4 + attrLen;
        length -= 4 + attrLen;
    }
    
    return false;
}

bool StunClient::ParseXorMappedAddressIPv6(const std::vector<uint8_t>& message, StunAddress& addr) {
    return ParseXorMappedAddress(message, addr);
}

bool StunClient::SendBindingRequest(SOCKET sock, const StunAddress& dest,
                                    bool changeIp, bool changePort,
                                    StunAddress& responseAddr, int timeoutMs) {
    StunHeader header;
    header.type = 0x0001;
    header.length = 0;
    header.magicCookie = 0x2112A442;
    GenerateTransactionId(header.transactionId);
    
    std::vector<uint8_t> request = header.Serialize();
    
    if (changeIp || changePort) {
        StunAttribute changeReq;
        changeReq.type = StunAttributeType::ChangeRequest;
        changeReq.value.resize(4, 0);
        if (changeIp) changeReq.value[0] = 0x04;
        if (changePort) changeReq.value[0] |= 0x02;
        std::vector<uint8_t> attrData = changeReq.Serialize();
        request.insert(request.end(), attrData.begin(), attrData.end());
        header.length = static_cast<uint16_t>(attrData.size());
    }
    
    if (dest.family == AddressFamily::IPv6) {
        sockaddr_in6 serverAddr = {};
        serverAddr.sin6_family = AF_INET6;
        serverAddr.sin6_port = htons(dest.port);
        inet_pton(AF_INET6, dest.ip.c_str(), &serverAddr.sin6_addr);
        
        int result = sendto(sock, reinterpret_cast<const char*>(request.data()), 
                            static_cast<int>(request.size()), 0,
                            reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr));
        if (result <= 0) return false;
        
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(sock, &readSet);
        
        timeval timeout;
        timeout.tv_sec = timeoutMs / 1000;
        timeout.tv_usec = (timeoutMs % 1000) * 1000;
        
        result = select(0, &readSet, nullptr, nullptr, &timeout);
        if (result <= 0) return false;
        
        uint8_t buffer[512];
        sockaddr_in6 fromAddr = {};
        int fromLen = sizeof(fromAddr);
        
        result = recvfrom(sock, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                          reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);
        if (result <= 0) return false;
        
        std::vector<uint8_t> response(buffer, buffer + result);
        return ParseXorMappedAddressIPv6(response, responseAddr);
    } else {
        sockaddr_in serverAddr = {};
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_port = htons(dest.port);
        inet_pton(AF_INET, dest.ip.c_str(), &serverAddr.sin_addr);
        
        int result = sendto(sock, reinterpret_cast<const char*>(request.data()), 
                            static_cast<int>(request.size()), 0,
                            reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr));
        if (result <= 0) return false;
        
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(sock, &readSet);
        
        timeval timeout;
        timeout.tv_sec = timeoutMs / 1000;
        timeout.tv_usec = (timeoutMs % 1000) * 1000;
        
        result = select(0, &readSet, nullptr, nullptr, &timeout);
        if (result <= 0) return false;
        
        uint8_t buffer[512];
        sockaddr_in fromAddr = {};
        int fromLen = sizeof(fromAddr);
        
        result = recvfrom(sock, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                          reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);
        if (result <= 0) return false;
        
        std::vector<uint8_t> response(buffer, buffer + result);
        return ParseXorMappedAddress(response, responseAddr);
    }
}

StunAddress StunClient::GetPublicAddress(int timeoutMs) {
    StunAddress addr;
    if (m_server.empty() || m_serverPort == 0) return addr;
    
    SOCKET sock = SocketHelper::CreateUdpSocket(m_family);
    if (sock == INVALID_SOCKET) return addr;
    
    SocketHelper::SetNonBlocking(sock, false);
    
    StunAddress serverAddr(m_server, m_serverPort, m_family);
    SendBindingRequest(sock, serverAddr, false, false, addr, timeoutMs);
    
    SocketHelper::CloseSocket(sock);
    return addr;
}

NATType StunClient::DetectNATType(int timeoutMs) {
    if (m_server.empty() || m_serverPort == 0) return NATType::Unknown;
    
    SOCKET sock = SocketHelper::CreateUdpSocket(m_family);
    if (sock == INVALID_SOCKET) return NATType::Unknown;
    
    SocketHelper::SetNonBlocking(sock, false);
    
    StunAddress serverAddr(m_server, m_serverPort, m_family);
    StunAddress mapped1, mapped2, mapped3;
    
    bool test1 = SendBindingRequest(sock, serverAddr, false, false, mapped1, timeoutMs);
    if (!test1) {
        SocketHelper::CloseSocket(sock);
        return NATType::Unknown;
    }
    
    bool test2 = SendBindingRequest(sock, serverAddr, true, true, mapped2, timeoutMs);
    
    if (!test2) {
        SocketHelper::CloseSocket(sock);
        return NATType::Unknown;
    }
    
    bool sameAddress = (mapped1.ip == mapped2.ip) && (mapped1.port == mapped2.port);
    
    if (mapped1.ip == "127.0.0.1" || mapped1.ip == "0.0.0.0" || 
        mapped1.ip == "::1" || mapped1.ip == "::") {
        SocketHelper::CloseSocket(sock);
        return NATType::None;
    }
    
    if (!sameAddress) {
        SocketHelper::CloseSocket(sock);
        return NATType::Symmetric;
    }
    
    bool test3 = SendBindingRequest(sock, serverAddr, false, true, mapped3, timeoutMs);
    
    SocketHelper::CloseSocket(sock);
    
    if (test3) {
        return NATType::FullCone;
    } else {
        return NATType::RestrictedCone;
    }
}

std::string StunClient::NATTypeToString(NATType type) {
    switch (type) {
        case NATType::Unknown: return "Unknown";
        case NATType::None: return "No NAT";
        case NATType::FullCone: return "Full Cone";
        case NATType::RestrictedCone: return "Restricted Cone";
        case NATType::PortRestrictedCone: return "Port Restricted Cone";
        case NATType::Symmetric: return "Symmetric";
        default: return "Unknown";
    }
}

} // namespace NAT
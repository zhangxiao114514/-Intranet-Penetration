#pragma once
#include "pch.h"
#include "SocketHelper.h"

namespace NAT {

enum class NATType {
    Unknown,
    None,
    FullCone,
    RestrictedCone,
    PortRestrictedCone,
    Symmetric
};

struct StunAddress {
    std::string ip;
    uint16_t port;
    AddressFamily family;
    
    StunAddress() : port(0), family(AddressFamily::IPv4) {}
    StunAddress(const std::string& ip_, uint16_t port_, AddressFamily family_ = AddressFamily::IPv4)
        : ip(ip_), port(port_), family(family_) {}
};

struct StunHeader {
    uint16_t type;
    uint16_t length;
    uint32_t magicCookie;
    uint8_t transactionId[12];
    
    std::vector<uint8_t> Serialize() const;
    bool Deserialize(const uint8_t* buffer, size_t size);
};

enum class StunAttributeType {
    MappedAddress = 0x0001,
    ResponseAddress = 0x0002,
    ChangeRequest = 0x0003,
    SourceAddress = 0x0004,
    ChangedAddress = 0x0005,
    Username = 0x0006,
    Password = 0x0007,
    MessageIntegrity = 0x0008,
    ErrorCode = 0x0009,
    UnknownAttributes = 0x000A,
    ReflectedFrom = 0x000B,
    XorMappedAddress = 0x0020,
    Software = 0x8022,
    AlternateServer = 0x8023,
    Fingerprint = 0x8028,
    XorMappedAddressIPv6 = 0x0021
};

struct StunAttribute {
    StunAttributeType type;
    std::vector<uint8_t> value;
    
    std::vector<uint8_t> Serialize() const;
    bool Deserialize(const uint8_t* buffer, size_t size);
};

class StunClient {
public:
    StunClient();
    ~StunClient();
    
    bool SetServer(const std::string& server, uint16_t port);
    bool SetAddressFamily(AddressFamily family);
    
    StunAddress GetPublicAddress(int timeoutMs = 3000);
    NATType DetectNATType(int timeoutMs = 5000);
    
    static std::string NATTypeToString(NATType type);
    
private:
    std::string m_server;
    uint16_t m_serverPort;
    AddressFamily m_family;
    
    bool SendBindingRequest(SOCKET sock, const StunAddress& dest, 
                            bool changeIp, bool changePort,
                            StunAddress& responseAddr, int timeoutMs);
    void GenerateTransactionId(uint8_t* id);
    bool ParseXorMappedAddress(const std::vector<uint8_t>& message, StunAddress& addr);
    bool ParseXorMappedAddressIPv6(const std::vector<uint8_t>& message, StunAddress& addr);
    uint32_t XorAddress(uint32_t address, const uint8_t* transactionId);
    uint16_t XorPort(uint16_t port, const uint8_t* transactionId);
};

} // namespace NAT
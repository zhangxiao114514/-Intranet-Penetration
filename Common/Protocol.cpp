#include "pch.h"
#include "Protocol.h"
#include <random>
#include <sstream>
#include <iomanip>

namespace NAT {

std::vector<uint8_t> Message::Serialize() const {
    std::vector<uint8_t> buffer;
    buffer.push_back(static_cast<uint8_t>(header.type));
    buffer.push_back(header.reserved);
    buffer.push_back(static_cast<uint8_t>(header.length >> 8));
    buffer.push_back(static_cast<uint8_t>(header.length & 0xFF));
    buffer.insert(buffer.end(), data.begin(), data.end());
    return buffer;
}

Message Message::Deserialize(const uint8_t* buffer, size_t size) {
    Message msg;
    if (size < 4) return msg;

    msg.header.type = static_cast<MessageType>(buffer[0]);
    msg.header.reserved = buffer[1];
    msg.header.length = (static_cast<uint16_t>(buffer[2]) << 8) | buffer[3];

    if (size >= 4 + msg.header.length) {
        msg.data.assign(buffer + 4, buffer + 4 + msg.header.length);
    }

    return msg;
}

std::string GenerateRoomId() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 9999);

    std::ostringstream oss;
    oss << "room_" << std::setfill('0') << std::setw(4) << dis(gen);
    return oss.str();
}

std::string GenerateClientId() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 999999);

    std::ostringstream oss;
    oss << "client_" << std::setfill('0') << std::setw(6) << dis(gen);
    return oss.str();
}

} // namespace NAT

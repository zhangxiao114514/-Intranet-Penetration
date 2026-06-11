#pragma once
#include "pch.h"

namespace NAT {

// 消息类型
enum class MessageType : uint8_t {
    Handshake = 0x01,        // 握手
    CreateRoom = 0x02,       // 创建房间
    JoinRoom = 0x03,         // 加入房间
    LeaveRoom = 0x04,        // 离开房间
    RoomList = 0x05,         // 房间列表
    DataForward = 0x06,      // 数据转发
    PortAssigned = 0x07,     // 端口分配通知
    Heartbeat = 0x08,        // 心跳
    Error = 0xFF             // 错误
};

// 消息头
struct MessageHeader {
    MessageType type;
    uint8_t reserved;
    uint16_t length;  // 数据长度
};

// 消息结构
struct Message {
    MessageHeader header;
    std::vector<uint8_t> data;

    std::vector<uint8_t> Serialize() const;
    static Message Deserialize(const uint8_t* buffer, size_t size);
};

// 房间信息
struct RoomInfo {
    std::string roomId;
    std::string name;
    uint16_t publicPort;      // 公网端口
    uint16_t internalPort;    // 内网端口
    std::string ownerId;      // 创建者ID
    int clientCount;          // 客户端数量
    time_t createTime;
};

// 握手消息
struct HandshakeData {
    std::string clientId;
    std::string version;
};

// 创建房间请求
struct CreateRoomRequest {
    std::string roomName;
    uint16_t internalPort;    // 内网服务端口
};

// 加入房间请求
struct JoinRoomRequest {
    std::string roomId;
};

// 端口分配通知
struct PortAssignedData {
    std::string roomId;
    uint16_t publicPort;
};

// 工具函数
std::string GenerateRoomId();
std::string GenerateClientId();

} // namespace NAT

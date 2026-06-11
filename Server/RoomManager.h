#pragma once
#include "../Common/pch.h"
#include "../Common/Protocol.h"
#include "../Common/ThreadPool.h"

namespace NAT {

// 房间状态
struct Room {
    std::string roomId;
    std::string name;
    uint16_t publicPort;        // 公网监听端口
    uint16_t internalPort;      // 内网服务端口
    std::string ownerId;
    SOCKET publicSocket;        // 公网监听socket
    std::vector<std::string> clients;  // 房间内的客户端ID列表
    time_t createTime;
    std::atomic<bool> active;

    // 端口映射：公网连接 -> 内网客户端socket
    std::map<SOCKET, SOCKET> connectionMap;
    std::mutex connectionMutex;
};

class RoomManager {
public:
    RoomManager();
    ~RoomManager();

    // 房间管理
    std::string CreateRoom(const std::string& roomName, uint16_t internalPort,
                           const std::string& ownerId);
    bool JoinRoom(const std::string& roomId, const std::string& clientId);
    bool LeaveRoom(const std::string& roomId, const std::string& clientId);
    void DeleteRoom(const std::string& roomId);

    // 房间查询
    Room* GetRoom(const std::string& roomId);
    std::vector<RoomInfo> GetRoomList();
    bool RoomExists(const std::string& roomId);

    // 端口管理
    uint16_t AllocatePort();
    void ReleasePort(uint16_t port);

    // 房间数据处理
    void HandlePublicConnection(Room* room);
    void ForwardData(Room* room, SOCKET fromSocket, SOCKET toSocket);

private:
    std::map<std::string, std::unique_ptr<Room>> rooms_;
    std::mutex roomsMutex_;
    std::set<uint16_t> usedPorts_;
    std::mutex portsMutex_;
    ThreadPool pool_;
    uint16_t portRangeStart_;
    uint16_t portRangeEnd_;

    void StartPublicListener(Room* room);
    void StopPublicListener(Room* room);
};

} // namespace NAT
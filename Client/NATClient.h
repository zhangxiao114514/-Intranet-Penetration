#pragma once
#include "../Common/pch.h"
#include "../Common/Protocol.h"
#include "../Common/ThreadPool.h"

namespace NAT {

class NATClient {
public:
    NATClient();
    ~NATClient();

    // 连接管理
    bool Connect(const std::string& serverIP, uint16_t serverPort);
    void Disconnect();
    bool IsConnected() const { return connected_; }

    // 房间操作
    bool CreateRoom(const std::string& roomName, uint16_t internalPort);
    bool JoinRoom(const std::string& roomId);
    void LeaveRoom();
    std::vector<RoomInfo> GetRoomList();

    // 获取当前房间信息
    std::string GetCurrentRoomId() const { return currentRoomId_; }
    uint16_t GetPublicPort() const { return publicPort_; }

    // 启动数据转发
    void StartForwarding();
    void StopForwarding();

private:
    SOCKET controlSocket_;
    std::string clientId_;
    std::string currentRoomId_;
    uint16_t publicPort_;
    uint16_t internalPort_;
    std::atomic<bool> connected_;
    std::atomic<bool> running_;
    std::atomic<bool> forwarding_;

    std::thread receiveThread_;
    std::thread heartbeatThread_;
    ThreadPool pool_;

    std::mutex socketMutex_;

    // 内网服务连接映射
    std::map<SOCKET, SOCKET> tunnelConnections_;
    std::mutex tunnelMutex_;

    // 房间列表同步
    std::vector<RoomInfo> roomList_;
    std::mutex roomListMutex_;
    std::condition_variable roomListCondition_;
    std::atomic<bool> waitingForRoomList_;

    void ReceiveLoop();
    void HeartbeatLoop();
    void HandleMessage(const Message& msg);
    bool SendMessage(MessageType type, const std::vector<uint8_t>& data);

    void HandlePortAssigned(const Message& msg);
    void HandleDataForward(const Message& msg);
    void HandleRoomList(const Message& msg);
    void HandleError(const Message& msg);

    // 数据转发
    void EstablishTunnel();
    void ForwardTunnelData(SOCKET publicSocket, SOCKET internalSocket);
};

} // namespace NAT
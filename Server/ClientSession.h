#pragma once
#include "../Common/pch.h"
#include "../Common/Protocol.h"
#include "RoomManager.h"

namespace NAT {

class ClientSession {
public:
    ClientSession(SOCKET socket, RoomManager* roomManager);
    ~ClientSession();

    void Start();
    void Stop();

    std::string GetClientId() const { return clientId_; }
    bool IsConnected() const { return connected_; }

private:
    SOCKET socket_;
    RoomManager* roomManager_;
    std::string clientId_;
    std::string currentRoomId_;
    std::atomic<bool> connected_;
    std::atomic<bool> running_;
    std::thread receiveThread_;

    void HandleMessage(const Message& msg);
    void SendResponse(MessageType type, const std::vector<uint8_t>& data);
    void ReceiveLoop();
    void HandleHandshake(const Message& msg);
    void HandleCreateRoom(const Message& msg);
    void HandleJoinRoom(const Message& msg);
    void HandleLeaveRoom(const Message& msg);
    void HandleRoomList();
    void HandleHeartbeat();
};

} // namespace NAT
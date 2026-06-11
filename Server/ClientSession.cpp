#include "ClientSession.h"
#include "../Common/SocketHelper.h"

namespace NAT {

ClientSession::ClientSession(SOCKET socket, RoomManager* roomManager)
    : socket_(socket), roomManager_(roomManager), connected_(true), running_(true) {
}

ClientSession::~ClientSession() {
    Stop();
}

void ClientSession::Start() {
    receiveThread_ = std::thread(&ClientSession::ReceiveLoop, this);
}

void ClientSession::Stop() {
    running_ = false;
    connected_ = false;

    if (receiveThread_.joinable()) {
        receiveThread_.join();
    }

    SocketHelper::CloseSocket(socket_);

    // 离开当前房间
    if (!currentRoomId_.empty()) {
        roomManager_->LeaveRoom(currentRoomId_, clientId_);
    }
}

void ClientSession::ReceiveLoop() {
    uint8_t buffer[4096];

    while (running_) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(socket_, &readSet);

        timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        int result = select(static_cast<int>(socket_ + 1), &readSet, nullptr, nullptr, &timeout);
        if (result > 0 && FD_ISSET(socket_, &readSet)) {
            int received = SocketHelper::Recv(socket_, buffer, sizeof(buffer));
            if (received <= 0) {
                std::cout << "客户端 " << clientId_ << " 断开连接" << std::endl;
                connected_ = false;
                running_ = false;
                break;
            }

            Message msg = Message::Deserialize(buffer, received);
            HandleMessage(msg);
        }
    }
}

void ClientSession::HandleMessage(const Message& msg) {
    switch (msg.header.type) {
        case MessageType::Handshake:
            HandleHandshake(msg);
            break;
        case MessageType::CreateRoom:
            HandleCreateRoom(msg);
            break;
        case MessageType::JoinRoom:
            HandleJoinRoom(msg);
            break;
        case MessageType::LeaveRoom:
            HandleLeaveRoom(msg);
            break;
        case MessageType::RoomList:
            HandleRoomList();
            break;
        case MessageType::Heartbeat:
            HandleHeartbeat();
            break;
        default:
            std::cout << "未知消息类型: " << static_cast<int>(msg.header.type) << std::endl;
            break;
    }
}

void ClientSession::SendResponse(MessageType type, const std::vector<uint8_t>& data) {
    Message msg;
    msg.header.type = type;
    msg.header.reserved = 0;
    msg.header.length = static_cast<uint16_t>(data.size());
    msg.data = data;

    std::vector<uint8_t> serialized = msg.Serialize();
    SocketHelper::SendAll(socket_, serialized.data(), serialized.size());
}

void ClientSession::HandleHandshake(const Message& msg) {
    // 解析握手数据
    std::string clientId(msg.data.begin(), msg.data.end());
    clientId_ = clientId.empty() ? GenerateClientId() : clientId;

    std::cout << "客户端握手成功: " << clientId_ << std::endl;

    // 发送确认
    SendResponse(MessageType::Handshake, std::vector<uint8_t>(clientId_.begin(), clientId_.end()));
}

void ClientSession::HandleCreateRoom(const Message& msg) {
    if (clientId_.empty()) {
        SendResponse(MessageType::Error, std::vector<uint8_t>{'E', 'R', 'R', '0', '1'});
        return;
    }

    // 解析创建房间请求
    std::string data(msg.data.begin(), msg.data.end());
    size_t pos = data.find(':');
    std::string roomName = data.substr(0, pos);
    uint16_t internalPort = static_cast<uint16_t>(std::stoi(data.substr(pos + 1)));

    std::string roomId = roomManager_->CreateRoom(roomName, internalPort, clientId_);
    if (roomId.empty()) {
        SendResponse(MessageType::Error, std::vector<uint8_t>{'E', 'R', 'R', '0', '2'});
        return;
    }

    currentRoomId_ = roomId;

    // 获取房间信息
    Room* room = roomManager_->GetRoom(roomId);
    if (room) {
        PortAssignedData portData;
        portData.roomId = roomId;
        portData.publicPort = room->publicPort;

        std::vector<uint8_t> response;
        response.insert(response.end(), portData.roomId.begin(), portData.roomId.end());
        response.push_back(':');
        response.push_back(static_cast<uint8_t>(portData.publicPort >> 8));
        response.push_back(static_cast<uint8_t>(portData.publicPort & 0xFF));

        SendResponse(MessageType::PortAssigned, response);
    }
}

void ClientSession::HandleJoinRoom(const Message& msg) {
    if (clientId_.empty()) {
        SendResponse(MessageType::Error, std::vector<uint8_t>{'E', 'R', 'R', '0', '1'});
        return;
    }

    std::string roomId(msg.data.begin(), msg.data.end());

    if (!roomManager_->JoinRoom(roomId, clientId_)) {
        SendResponse(MessageType::Error, std::vector<uint8_t>{'E', 'R', 'R', '0', '3'});
        return;
    }

    currentRoomId_ = roomId;

    // 获取房间信息
    Room* room = roomManager_->GetRoom(roomId);
    if (room) {
        PortAssignedData portData;
        portData.roomId = roomId;
        portData.publicPort = room->publicPort;

        std::vector<uint8_t> response;
        response.insert(response.end(), portData.roomId.begin(), portData.roomId.end());
        response.push_back(':');
        response.push_back(static_cast<uint8_t>(portData.publicPort >> 8));
        response.push_back(static_cast<uint8_t>(portData.publicPort & 0xFF));

        SendResponse(MessageType::PortAssigned, response);
    }
}

void ClientSession::HandleLeaveRoom(const Message& msg) {
    if (currentRoomId_.empty()) {
        return;
    }

    roomManager_->LeaveRoom(currentRoomId_, clientId_);
    currentRoomId_ = "";
}

void ClientSession::HandleRoomList() {
    std::vector<RoomInfo> rooms = roomManager_->GetRoomList();

    std::string response;
    for (const auto& room : rooms) {
        response += room.roomId + ":" + room.name + ":" +
                    std::to_string(room.publicPort) + ":" +
                    std::to_string(room.clientCount) + ";";
    }

    SendResponse(MessageType::RoomList, std::vector<uint8_t>(response.begin(), response.end()));
}

void ClientSession::HandleHeartbeat() {
    SendResponse(MessageType::Heartbeat, std::vector<uint8_t>{'O', 'K'});
}

} // namespace NAT
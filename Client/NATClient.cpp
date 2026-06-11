#include "NATClient.h"
#include "../Common/SocketHelper.h"

namespace NAT {

NATClient::NATClient()
    : controlSocket_(INVALID_SOCKET), publicPort_(0), internalPort_(0),
      connected_(false), running_(false), forwarding_(false), pool_(4),
      waitingForRoomList_(false) {
    clientId_ = GenerateClientId();
}

NATClient::~NATClient() {
    Disconnect();
}

bool NATClient::Connect(const std::string& serverIP, uint16_t serverPort) {
    if (connected_) {
        return false;
    }

    controlSocket_ = SocketHelper::CreateTcpSocket();
    if (controlSocket_ == INVALID_SOCKET) {
        std::cerr << "创建socket失败" << std::endl;
        return false;
    }

    if (!SocketHelper::Connect(controlSocket_, serverIP, serverPort)) {
        std::cerr << "连接服务器失败" << std::endl;
        SocketHelper::CloseSocket(controlSocket_);
        return false;
    }

    // 发送握手消息
    if (!SendMessage(MessageType::Handshake,
                     std::vector<uint8_t>(clientId_.begin(), clientId_.end()))) {
        std::cerr << "发送握手消息失败" << std::endl;
        SocketHelper::CloseSocket(controlSocket_);
        return false;
    }

    connected_ = true;
    running_ = true;

    // 启动接收线程
    receiveThread_ = std::thread(&NATClient::ReceiveLoop, this);

    // 启动心跳线程
    heartbeatThread_ = std::thread(&NATClient::HeartbeatLoop, this);

    std::cout << "已连接到服务器: " << serverIP << ":" << serverPort << std::endl;
    std::cout << "客户端ID: " << clientId_ << std::endl;

    return true;
}

void NATClient::Disconnect() {
    running_ = false;
    connected_ = false;
    forwarding_ = false;

    if (receiveThread_.joinable()) {
        receiveThread_.join();
    }

    if (heartbeatThread_.joinable()) {
        heartbeatThread_.join();
    }

    // 关闭所有隧道连接
    {
        std::lock_guard<std::mutex> lock(tunnelMutex_);
        for (auto& pair : tunnelConnections_) {
            SocketHelper::CloseSocket(pair.first);
            SocketHelper::CloseSocket(pair.second);
        }
        tunnelConnections_.clear();
    }

    SocketHelper::CloseSocket(controlSocket_);

    std::cout << "已断开连接" << std::endl;
}

bool NATClient::CreateRoom(const std::string& roomName, uint16_t internalPort) {
    if (!connected_) {
        std::cerr << "未连接到服务器" << std::endl;
        return false;
    }

    internalPort_ = internalPort;

    std::string data = roomName + ":" + std::to_string(internalPort);
    return SendMessage(MessageType::CreateRoom,
                       std::vector<uint8_t>(data.begin(), data.end()));
}

bool NATClient::JoinRoom(const std::string& roomId) {
    if (!connected_) {
        std::cerr << "未连接到服务器" << std::endl;
        return false;
    }

    return SendMessage(MessageType::JoinRoom,
                       std::vector<uint8_t>(roomId.begin(), roomId.end()));
}

void NATClient::LeaveRoom() {
    if (!connected_ || currentRoomId_.empty()) {
        return;
    }

    SendMessage(MessageType::LeaveRoom, std::vector<uint8_t>());
    currentRoomId_ = "";
    publicPort_ = 0;
    forwarding_ = false;
}

std::vector<RoomInfo> NATClient::GetRoomList() {
    if (!connected_) {
        return {};
    }

    {
        std::lock_guard<std::mutex> lock(roomListMutex_);
        roomList_.clear();
    }

    waitingForRoomList_ = true;
    SendMessage(MessageType::RoomList, std::vector<uint8_t>());

    std::unique_lock<std::mutex> lock(roomListMutex_);
    if (roomListCondition_.wait_for(lock, std::chrono::seconds(5),
                                     [this]() { return !waitingForRoomList_; })) {
        return roomList_;
    }

    std::cerr << "获取房间列表超时" << std::endl;
    return {};
}

void NATClient::StartForwarding() {
    if (!connected_ || currentRoomId_.empty()) {
        std::cerr << "未加入房间，无法启动转发" << std::endl;
        return;
    }

    forwarding_ = true;
    std::cout << "启动数据转发..." << std::endl;
}

void NATClient::StopForwarding() {
    forwarding_ = false;

    std::lock_guard<std::mutex> lock(tunnelMutex_);
    for (auto& pair : tunnelConnections_) {
        SocketHelper::CloseSocket(pair.first);
        SocketHelper::CloseSocket(pair.second);
    }
    tunnelConnections_.clear();
}

void NATClient::ReceiveLoop() {
    uint8_t buffer[4096];

    while (running_) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(controlSocket_, &readSet);

        timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        int result = select(static_cast<int>(controlSocket_ + 1), &readSet, nullptr, nullptr, &timeout);
        if (result > 0 && FD_ISSET(controlSocket_, &readSet)) {
            int received = SocketHelper::Recv(controlSocket_, buffer, sizeof(buffer));
            if (received <= 0) {
                std::cout << "与服务器的连接断开" << std::endl;
                connected_ = false;
                running_ = false;
                break;
            }

            Message msg = Message::Deserialize(buffer, received);
            HandleMessage(msg);
        }
    }
}

void NATClient::HeartbeatLoop() {
    while (running_) {
        std::this_thread::sleep_for(std::chrono::seconds(30));

        if (connected_) {
            SendMessage(MessageType::Heartbeat, std::vector<uint8_t>{'P', 'I', 'N', 'G'});
        }
    }
}

void NATClient::HandleMessage(const Message& msg) {
    switch (msg.header.type) {
        case MessageType::Handshake:
            std::cout << "握手成功" << std::endl;
            break;
        case MessageType::PortAssigned:
            HandlePortAssigned(msg);
            break;
        case MessageType::RoomList:
            HandleRoomList(msg);
            break;
        case MessageType::DataForward:
            HandleDataForward(msg);
            break;
        case MessageType::Heartbeat:
            std::cout << "心跳响应" << std::endl;
            break;
        case MessageType::Error:
            HandleError(msg);
            break;
        default:
            std::cout << "未知消息类型: " << static_cast<int>(msg.header.type) << std::endl;
            break;
    }
}

bool NATClient::SendMessage(MessageType type, const std::vector<uint8_t>& data) {
    std::lock_guard<std::mutex> lock(socketMutex_);

    Message msg;
    msg.header.type = type;
    msg.header.reserved = 0;
    msg.header.length = static_cast<uint16_t>(data.size());
    msg.data = data;

    std::vector<uint8_t> serialized = msg.Serialize();
    return SocketHelper::SendAll(controlSocket_, serialized.data(), serialized.size()) > 0;
}

void NATClient::HandlePortAssigned(const Message& msg) {
    std::string data(msg.data.begin(), msg.data.end());
    size_t pos = data.find(':');

    currentRoomId_ = data.substr(0, pos);
    publicPort_ = static_cast<uint16_t>((msg.data[pos + 1] << 8) | msg.data[pos + 2]);

    std::cout << "\n房间已分配:" << std::endl;
    std::cout << "  房间ID: " << currentRoomId_ << std::endl;
    std::cout << "  公网端口: " << publicPort_ << std::endl;
    std::cout << "  内网端口: " << internalPort_ << std::endl;
    std::cout << "\n外网用户可通过公网端口 " << publicPort_ << " 访问您的内网服务" << std::endl;
}

void NATClient::HandleDataForward(const Message& msg) {
    // 处理数据转发请求
    // 在实际实现中，这里需要建立隧道连接
    std::cout << "收到数据转发请求" << std::endl;
}

void NATClient::HandleRoomList(const Message& msg) {
    std::string data(msg.data.begin(), msg.data.end());

    std::cout << "\n房间列表:" << std::endl;

    std::vector<RoomInfo> rooms;

    if (data.empty()) {
        std::cout << "  (无房间)" << std::endl;
    } else {
        // 解析房间列表
        size_t start = 0;
        size_t end = data.find(';');

        while (end != std::string::npos) {
            std::string roomStr = data.substr(start, end - start);
            size_t pos1 = roomStr.find(':');
            size_t pos2 = roomStr.find(':', pos1 + 1);
            size_t pos3 = roomStr.find(':', pos2 + 1);

            std::string roomId = roomStr.substr(0, pos1);
            std::string name = roomStr.substr(pos1 + 1, pos2 - pos1 - 1);
            uint16_t port = static_cast<uint16_t>(std::stoi(roomStr.substr(pos2 + 1, pos3 - pos2 - 1)));
            int clients = std::stoi(roomStr.substr(pos3 + 1));

            rooms.push_back({roomId, name, port, clients});

            std::cout << "  " << roomId << " - " << name
                      << " (端口: " << port << ", 客户端: " << clients << ")" << std::endl;

            start = end + 1;
            end = data.find(';', start);
        }
    }

    if (waitingForRoomList_) {
        {
            std::lock_guard<std::mutex> lock(roomListMutex_);
            roomList_ = std::move(rooms);
        }
        waitingForRoomList_ = false;
        roomListCondition_.notify_one();
    }
}

void NATClient::HandleError(const Message& msg) {
    std::string error(msg.data.begin(), msg.data.end());
    std::cerr << "错误: " << error << std::endl;
}

void NATClient::EstablishTunnel() {
    // 建立隧道连接的简化实现
    // 实际需要与服务端协调建立数据通道
    std::cout << "建立隧道连接..." << std::endl;
}

void NATClient::ForwardTunnelData(SOCKET publicSocket, SOCKET internalSocket) {
    uint8_t buffer[4096];

    while (forwarding_) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(publicSocket, &readSet);
        FD_SET(internalSocket, &readSet);

        timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        SOCKET maxSocket = std::max(publicSocket, internalSocket);
        int result = select(static_cast<int>(maxSocket + 1), &readSet, nullptr, nullptr, &timeout);

        if (result > 0) {
            if (FD_ISSET(publicSocket, &readSet)) {
                int received = SocketHelper::Recv(publicSocket, buffer, sizeof(buffer));
                if (received <= 0) break;
                SocketHelper::Send(internalSocket, buffer, received);
            }

            if (FD_ISSET(internalSocket, &readSet)) {
                int received = SocketHelper::Recv(internalSocket, buffer, sizeof(buffer));
                if (received <= 0) break;
                SocketHelper::Send(publicSocket, buffer, received);
            }
        }
    }

    SocketHelper::CloseSocket(publicSocket);
    SocketHelper::CloseSocket(internalSocket);

    std::lock_guard<std::mutex> lock(tunnelMutex_);
    tunnelConnections_.erase(publicSocket);
    tunnelConnections_.erase(internalSocket);
}

} // namespace NAT
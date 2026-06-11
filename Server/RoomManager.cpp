#include "RoomManager.h"
#include "../Common/SocketHelper.h"

namespace NAT {

RoomManager::RoomManager()
    : portRangeStart_(10000), portRangeEnd_(60000), pool_(8) {
}

RoomManager::~RoomManager() {
    std::lock_guard<std::mutex> lock(roomsMutex_);
    for (auto& pair : rooms_) {
        StopPublicListener(pair.second.get());
    }
    rooms_.clear();
}

std::string RoomManager::CreateRoom(const std::string& roomName,
                                     uint16_t internalPort,
                                     const std::string& ownerId) {
    std::lock_guard<std::mutex> lock(roomsMutex_);

    // 分配公网端口
    uint16_t publicPort = AllocatePort();
    if (publicPort == 0) {
        return "";
    }

    // 创建房间
    std::string roomId = GenerateRoomId();
    auto room = std::make_unique<Room>();
    room->roomId = roomId;
    room->name = roomName;
    room->publicPort = publicPort;
    room->internalPort = internalPort;
    room->ownerId = ownerId;
    room->createTime = time(nullptr);
    room->active = true;
    room->clients.push_back(ownerId);

    // 创建公网监听socket
    room->publicSocket = SocketHelper::CreateTcpSocket();
    if (room->publicSocket == INVALID_SOCKET) {
        ReleasePort(publicPort);
        return "";
    }

    SocketHelper::SetReuseAddr(room->publicSocket);
    if (!SocketHelper::Bind(room->publicSocket, publicPort)) {
        SocketHelper::CloseSocket(room->publicSocket);
        ReleasePort(publicPort);
        return "";
    }

    if (!SocketHelper::Listen(room->publicSocket)) {
        SocketHelper::CloseSocket(room->publicSocket);
        ReleasePort(publicPort);
        return "";
    }

    rooms_[roomId] = std::move(room);

    // 启动公网监听线程
    StartPublicListener(rooms_[roomId].get());

    std::cout << "房间创建成功: " << roomId
              << " 公网端口: " << publicPort
              << " 内网端口: " << internalPort << std::endl;

    return roomId;
}

bool RoomManager::JoinRoom(const std::string& roomId, const std::string& clientId) {
    std::lock_guard<std::mutex> lock(roomsMutex_);

    auto it = rooms_.find(roomId);
    if (it == rooms_.end()) {
        return false;
    }

    Room* room = it->second.get();
    if (std::find(room->clients.begin(), room->clients.end(), clientId) != room->clients.end()) {
        return false;  // 已经在房间中
    }

    room->clients.push_back(clientId);
    std::cout << "客户端 " << clientId << " 加入房间 " << roomId << std::endl;
    return true;
}

bool RoomManager::LeaveRoom(const std::string& roomId, const std::string& clientId) {
    std::lock_guard<std::mutex> lock(roomsMutex_);

    auto it = rooms_.find(roomId);
    if (it == rooms_.end()) {
        return false;
    }

    Room* room = it->second.get();
    auto clientIt = std::find(room->clients.begin(), room->clients.end(), clientId);
    if (clientIt == room->clients.end()) {
        return false;
    }

    room->clients.erase(clientIt);

    // 如果房间没有客户端了，删除房间
    if (room->clients.empty()) {
        DeleteRoom(roomId);
    }

    std::cout << "客户端 " << clientId << " 离开房间 " << roomId << std::endl;
    return true;
}

void RoomManager::DeleteRoom(const std::string& roomId) {
    auto it = rooms_.find(roomId);
    if (it == rooms_.end()) {
        return;
    }

    Room* room = it->second.get();
    StopPublicListener(room);
    ReleasePort(room->publicPort);
    rooms_.erase(it);

    std::cout << "房间 " << roomId << " 已删除" << std::endl;
}

Room* RoomManager::GetRoom(const std::string& roomId) {
    std::lock_guard<std::mutex> lock(roomsMutex_);
    auto it = rooms_.find(roomId);
    return it != rooms_.end() ? it->second.get() : nullptr;
}

std::vector<RoomInfo> RoomManager::GetRoomList() {
    std::lock_guard<std::mutex> lock(roomsMutex_);
    std::vector<RoomInfo> list;

    for (const auto& pair : rooms_) {
        RoomInfo info;
        info.roomId = pair.second->roomId;
        info.name = pair.second->name;
        info.publicPort = pair.second->publicPort;
        info.internalPort = pair.second->internalPort;
        info.ownerId = pair.second->ownerId;
        info.clientCount = static_cast<int>(pair.second->clients.size());
        info.createTime = pair.second->createTime;
        list.push_back(info);
    }

    return list;
}

bool RoomManager::RoomExists(const std::string& roomId) {
    std::lock_guard<std::mutex> lock(roomsMutex_);
    return rooms_.find(roomId) != rooms_.end();
}

uint16_t RoomManager::AllocatePort() {
    std::lock_guard<std::mutex> lock(portsMutex_);

    for (uint16_t port = portRangeStart_; port <= portRangeEnd_; ++port) {
        if (usedPorts_.find(port) == usedPorts_.end()) {
            // 检查端口是否真的可用
            uint16_t available = SocketHelper::GetAvailablePort(port, port);
            if (available == port) {
                usedPorts_.insert(port);
                return port;
            }
        }
    }

    return 0;
}

void RoomManager::ReleasePort(uint16_t port) {
    std::lock_guard<std::mutex> lock(portsMutex_);
    usedPorts_.erase(port);
}

void RoomManager::HandlePublicConnection(Room* room) {
    while (room->active) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(room->publicSocket, &readSet);

        timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        int result = select(0, &readSet, nullptr, nullptr, &timeout);
        if (result > 0 && FD_ISSET(room->publicSocket, &readSet)) {
            sockaddr_in clientAddr = {};
            int addrLen = sizeof(clientAddr);
            SOCKET clientSocket = accept(room->publicSocket,
                                          reinterpret_cast<sockaddr*>(&clientAddr),
                                          &addrLen);

            if (clientSocket != INVALID_SOCKET) {
                char clientIP[INET_ADDRSTRLEN] = {0};
                inet_ntop(AF_INET, &clientAddr.sin_addr, clientIP, sizeof(clientIP));
                std::cout << "公网连接来自: " << clientIP
                          << " 端口: " << ntohs(clientAddr.sin_port) << std::endl;

                // 这里需要通知内网客户端建立连接
                // 在实际实现中，需要通过控制通道通知客户端
                pool_.Enqueue([this, room, clientSocket] {
                    // 等待内网客户端连接建立
                    // 这里简化处理，实际需要通过控制通道协调
                    std::cout << "处理公网连接..." << std::endl;
                });
            }
        }
    }
}

void RoomManager::ForwardData(Room* room, SOCKET fromSocket, SOCKET toSocket) {
    uint8_t buffer[4096];

    while (room->active) {
        int received = SocketHelper::Recv(fromSocket, buffer, sizeof(buffer));
        if (received <= 0) {
            break;
        }

        int sent = SocketHelper::Send(toSocket, buffer, received);
        if (sent <= 0) {
            break;
        }
    }

    SocketHelper::CloseSocket(fromSocket);
    SocketHelper::CloseSocket(toSocket);

    std::lock_guard<std::mutex> lock(room->connectionMutex);
    room->connectionMap.erase(fromSocket);
    room->connectionMap.erase(toSocket);
}

void RoomManager::StartPublicListener(Room* room) {
    std::thread listener([this, room] {
        HandlePublicConnection(room);
    });
    listener.detach();
}

void RoomManager::StopPublicListener(Room* room) {
    room->active = false;
    SocketHelper::CloseSocket(room->publicSocket);
}

} // namespace NAT
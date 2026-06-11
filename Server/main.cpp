#include "../Common/pch.h"
#include "../Common/SocketHelper.h"
#include "RoomManager.h"
#include "ClientSession.h"

using namespace NAT;

int main(int argc, char* argv[]) {
    // 初始化Winsock
    if (!SocketHelper::Initialize()) {
        std::cerr << "Winsock初始化失败" << std::endl;
        return 1;
    }

    // 默认控制端口
    uint16_t controlPort = 8888;
    if (argc > 1) {
        controlPort = static_cast<uint16_t>(std::stoi(argv[1]));
    }

    std::cout << "内网穿透服务端启动" << std::endl;
    std::cout << "控制端口: " << controlPort << std::endl;
    std::cout << "公网端口范围: 10000-60000 (自动分配)" << std::endl;

    // 创建房间管理器
    RoomManager roomManager;

    // 创建控制socket
    SOCKET controlSocket = SocketHelper::CreateTcpSocket();
    if (controlSocket == INVALID_SOCKET) {
        std::cerr << "创建socket失败: " << SocketHelper::GetLastErrorMessage() << std::endl;
        SocketHelper::Cleanup();
        return 1;
    }

    SocketHelper::SetReuseAddr(controlSocket);
    if (!SocketHelper::Bind(controlSocket, controlPort)) {
        std::cerr << "绑定端口失败: " << SocketHelper::GetLastErrorMessage() << std::endl;
        SocketHelper::CloseSocket(controlSocket);
        SocketHelper::Cleanup();
        return 1;
    }

    if (!SocketHelper::Listen(controlSocket)) {
        std::cerr << "监听失败: " << SocketHelper::GetLastErrorMessage() << std::endl;
        SocketHelper::CloseSocket(controlSocket);
        SocketHelper::Cleanup();
        return 1;
    }

    std::cout << "服务端已启动，等待客户端连接..." << std::endl;
    std::cout << "使用 Ctrl+C 停止服务" << std::endl;

    // 客户端会话列表
    std::vector<std::unique_ptr<ClientSession>> sessions;
    std::mutex sessionsMutex;

    // 主循环
    while (true) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(controlSocket, &readSet);

        timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        int result = select(static_cast<int>(controlSocket + 1), &readSet, nullptr, nullptr, &timeout);
        if (result > 0 && FD_ISSET(controlSocket, &readSet)) {
            sockaddr_in clientAddr = {};
            int addrLen = sizeof(clientAddr);
            SOCKET clientSocket = accept(controlSocket,
                                          reinterpret_cast<sockaddr*>(&clientAddr),
                                          &addrLen);

            if (clientSocket != INVALID_SOCKET) {
                char clientIP[INET_ADDRSTRLEN] = {0};
                inet_ntop(AF_INET, &clientAddr.sin_addr, clientIP, sizeof(clientIP));

                std::cout << "\n新客户端连接: " << clientIP
                          << ":" << ntohs(clientAddr.sin_port) << std::endl;

                SocketHelper::SetKeepAlive(clientSocket);

                auto session = std::make_unique<ClientSession>(clientSocket, &roomManager);
                session->Start();

                std::lock_guard<std::mutex> lock(sessionsMutex);
                sessions.push_back(std::move(session));
            }
        }

        // 清理断开的会话
        {
            std::lock_guard<std::mutex> lock(sessionsMutex);
            sessions.erase(
                std::remove_if(sessions.begin(), sessions.end(),
                    [](const std::unique_ptr<ClientSession>& s) {
                        return !s->IsConnected();
                    }),
                sessions.end()
            );
        }
    }

    // 清理
    SocketHelper::CloseSocket(controlSocket);
    SocketHelper::Cleanup();

    return 0;
}
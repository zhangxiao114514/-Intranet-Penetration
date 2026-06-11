#include "../Common/pch.h"
#include "../Common/SocketHelper.h"
#include "NATClient.h"

using namespace NAT;

void PrintHelp() {
    std::cout << "\n内网穿透客户端命令:" << std::endl;
    std::cout << "  connect <server_ip> <server_port>  - 连接服务器" << std::endl;
    std::cout << "  create <room_name> <local_port>    - 创建房间" << std::endl;
    std::cout << "  join <room_id>                     - 加入房间" << std::endl;
    std::cout << "  leave                              - 离开房间" << std::endl;
    std::cout << "  list                               - 获取房间列表" << std::endl;
    std::cout << "  start                              - 启动数据转发" << std::endl;
    std::cout << "  stop                               - 停止数据转发" << std::endl;
    std::cout << "  disconnect                         - 断开连接" << std::endl;
    std::cout << "  help                               - 显示帮助" << std::endl;
    std::cout << "  quit                               - 退出程序" << std::endl;
}

int main(int argc, char* argv[]) {
    // 初始化Winsock
    if (!SocketHelper::Initialize()) {
        std::cerr << "Winsock初始化失败" << std::endl;
        return 1;
    }

    std::cout << "内网穿透客户端" << std::endl;
    std::cout << "================" << std::endl;

    NATClient client;

    // 如果提供了命令行参数，直接连接
    if (argc >= 3) {
        std::string serverIP = argv[1];
        uint16_t serverPort = static_cast<uint16_t>(std::stoi(argv[2]));

        if (client.Connect(serverIP, serverPort)) {
            if (argc >= 5) {
                std::string roomName = argv[3];
                uint16_t localPort = static_cast<uint16_t>(std::stoi(argv[4]));
                client.CreateRoom(roomName, localPort);
            }
        }
    }

    PrintHelp();

    // 命令行交互
    std::string command;
    while (true) {
        std::cout << "\n> ";
        std::getline(std::cin, command);

        if (command.empty()) continue;

        // 解析命令
        std::istringstream iss(command);
        std::string cmd;
        iss >> cmd;

        if (cmd == "connect") {
            std::string serverIP;
            uint16_t serverPort;

            iss >> serverIP >> serverPort;

            if (serverIP.empty() || serverPort == 0) {
                std::cout << "用法: connect <server_ip> <server_port>" << std::endl;
                continue;
            }

            client.Connect(serverIP, serverPort);
        }
        else if (cmd == "create") {
            std::string roomName;
            uint16_t localPort;

            iss >> roomName >> localPort;

            if (roomName.empty() || localPort == 0) {
                std::cout << "用法: create <room_name> <local_port>" << std::endl;
                continue;
            }

            client.CreateRoom(roomName, localPort);
        }
        else if (cmd == "join") {
            std::string roomId;
            iss >> roomId;

            if (roomId.empty()) {
                std::cout << "用法: join <room_id>" << std::endl;
                continue;
            }

            client.JoinRoom(roomId);
        }
        else if (cmd == "leave") {
            client.LeaveRoom();
        }
        else if (cmd == "list") {
            client.GetRoomList();
        }
        else if (cmd == "start") {
            client.StartForwarding();
        }
        else if (cmd == "stop") {
            client.StopForwarding();
        }
        else if (cmd == "disconnect") {
            client.Disconnect();
        }
        else if (cmd == "help") {
            PrintHelp();
        }
        else if (cmd == "quit" || cmd == "exit") {
            client.Disconnect();
            break;
        }
        else {
            std::cout << "未知命令: " << cmd << std::endl;
            PrintHelp();
        }
    }

    SocketHelper::Cleanup();
    return 0;
}
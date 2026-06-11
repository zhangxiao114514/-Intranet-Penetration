#include "pch.h"
#include "ConnectionManager.h"
#include "SocketHelper.h"

namespace NAT {

ConnectionManager::ConnectionManager() 
    : m_socket(INVALID_SOCKET), m_remotePort(0),
      m_state(ConnectionState::Disconnected), m_mode(ConnectionMode::Direct),
      m_running(false), m_reconnectAttempts(0), m_currentReconnectDelay(0),
      m_lastHeartbeatTime(0), m_heartbeatReceived(false) {}

ConnectionManager::~ConnectionManager() {
    StopConnection();
}

void ConnectionManager::SetConfig(const ConnectionConfig& config) {
    m_config = config;
}

void ConnectionManager::SetCallbacks(ConnectionCallback stateCallback, DataReceivedCallback dataCallback) {
    m_stateCallback = stateCallback;
    m_dataCallback = dataCallback;
}

void ConnectionManager::UpdateState(ConnectionState newState, const std::string& reason) {
    m_state = newState;
    if (m_stateCallback) {
        m_stateCallback(newState, reason);
    }
}

bool ConnectionManager::StartConnection(SOCKET sock, const std::string& remoteIp, uint16_t remotePort) {
    if (m_running) {
        StopConnection();
    }

    m_socket = sock;
    m_remoteIp = remoteIp;
    m_remotePort = remotePort;
    
    ResetReconnectState();
    
    m_running = true;
    UpdateState(ConnectionState::Connected, "Connection started");
    
    m_receiveThread = std::thread(&ConnectionManager::ReceiveLoop, this);
    m_heartbeatThread = std::thread(&ConnectionManager::HeartbeatLoop, this);
    
    return true;
}

void ConnectionManager::StopConnection() {
    m_running = false;
    
    if (m_heartbeatThread.joinable()) {
        m_heartbeatThread.join();
    }
    if (m_receiveThread.joinable()) {
        m_receiveThread.join();
    }
    
    std::lock_guard<std::mutex> lock(m_socketMutex);
    if (m_socket != INVALID_SOCKET) {
        SocketHelper::CloseSocket(m_socket);
        m_socket = INVALID_SOCKET;
    }
    
    UpdateState(ConnectionState::Disconnected, "Connection stopped");
}

void ConnectionManager::ResetReconnectState() {
    m_reconnectAttempts = 0;
    m_currentReconnectDelay = m_config.initialReconnectDelay;
    m_lastHeartbeatTime = 0;
    m_heartbeatReceived = true;
}

void ConnectionManager::SendHeartbeat() {
    const uint8_t heartbeatData[] = {0x50, 0x49, 0x4E, 0x47};
    
    std::lock_guard<std::mutex> lock(m_socketMutex);
    if (m_socket != INVALID_SOCKET && !m_remoteIp.empty()) {
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(m_remotePort);
        inet_pton(AF_INET, m_remoteIp.c_str(), &addr.sin_addr);
        
        sendto(m_socket, reinterpret_cast<const char*>(heartbeatData), sizeof(heartbeatData), 0,
               reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    }
}

bool ConnectionManager::CheckHeartbeatTimeout() {
    uint64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    
    if (!m_heartbeatReceived && (now - m_lastHeartbeatTime) > m_config.heartbeatTimeout) {
        return true;
    }
    
    return false;
}

void ConnectionManager::ScheduleReconnect() {
    std::lock_guard<std::mutex> lock(m_reconnectMutex);
    
    if (m_config.maxReconnectAttempts > 0 && m_reconnectAttempts >= m_config.maxReconnectAttempts) {
        UpdateState(ConnectionState::Failed, "Max reconnect attempts reached");
        return;
    }
    
    UpdateState(ConnectionState::Reconnecting, 
        "Reconnect attempt " + std::to_string(m_reconnectAttempts + 1));
    
    Sleep(m_currentReconnectDelay);
    
    m_reconnectAttempts++;
    m_currentReconnectDelay = std::min(m_currentReconnectDelay * 2, m_config.maxReconnectDelay);
    
    ResetReconnectState();
    UpdateState(ConnectionState::Connected, "Reconnect successful");
}

void ConnectionManager::HeartbeatLoop() {
    while (m_running) {
        SendHeartbeat();
        m_lastHeartbeatTime = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        m_heartbeatReceived = false;
        
        for (int i = 0; i < m_config.heartbeatInterval / 100; ++i) {
            if (!m_running) return;
            
            if (CheckHeartbeatTimeout()) {
                ScheduleReconnect();
                return;
            }
            
            Sleep(100);
        }
    }
}

void ConnectionManager::ReceiveLoop() {
    while (m_running) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(m_socket, &readSet);
        
        timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;
        
        int result = select(static_cast<int>(m_socket + 1), &readSet, nullptr, nullptr, &timeout);
        if (result <= 0) {
            continue;
        }
        
        uint8_t buffer[4096];
        sockaddr_in fromAddr = {};
        int fromLen = sizeof(fromAddr);
        
        result = recvfrom(m_socket, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                          reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);
        
        if (result <= 0) {
            if (m_running) {
                ScheduleReconnect();
            }
            return;
        }
        
        if (result == 4 && buffer[0] == 0x50 && buffer[1] == 0x49 && 
            buffer[2] == 0x4E && buffer[3] == 0x47) {
            m_heartbeatReceived = true;
            
            SendHeartbeat();
        } else {
            if (m_dataCallback) {
                char ipStr[INET_ADDRSTRLEN] = {0};
                inet_ntop(AF_INET, &fromAddr.sin_addr, ipStr, sizeof(ipStr));
                m_dataCallback(buffer, result, ipStr, ntohs(fromAddr.sin_port));
            }
        }
    }
}

int ConnectionManager::SendData(const uint8_t* data, size_t size) {
    if (m_state != ConnectionState::Connected) {
        return -1;
    }
    
    return SendDataTo(m_remoteIp, m_remotePort, data, size);
}

int ConnectionManager::SendDataTo(const std::string& ip, uint16_t port, const uint8_t* data, size_t size) {
    std::lock_guard<std::mutex> lock(m_socketMutex);
    
    if (m_socket == INVALID_SOCKET) {
        return -1;
    }
    
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);
    
    return sendto(m_socket, reinterpret_cast<const char*>(data), static_cast<int>(size), 0,
                  reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
}

ConnectionState ConnectionManager::GetState() const {
    return m_state;
}

ConnectionMode ConnectionManager::GetMode() const {
    return m_mode;
}

void ConnectionManager::SetMode(ConnectionMode mode) {
    m_mode = mode;
}

void ConnectionManager::SetRemoteAddress(const std::string& ip, uint16_t port) {
    m_remoteIp = ip;
    m_remotePort = port;
}

} // namespace NAT
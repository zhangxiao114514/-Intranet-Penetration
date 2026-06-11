#pragma once
#include "pch.h"
#include <functional>
#include <atomic>
#include <mutex>

namespace NAT {

enum class ConnectionState {
    Disconnected,
    Connecting,
    Connected,
    Reconnecting,
    Failed
};

enum class ConnectionMode {
    Direct,
    P2P,
    Relay
};

struct ConnectionConfig {
    int heartbeatInterval = 5000;
    int heartbeatTimeout = 15000;
    int initialReconnectDelay = 1000;
    int maxReconnectDelay = 30000;
    int maxReconnectAttempts = 0;
};

class ConnectionManager {
public:
    using ConnectionCallback = std::function<void(ConnectionState state, const std::string& reason)>;
    using DataReceivedCallback = std::function<void(const uint8_t* data, size_t size, const std::string& fromIp, uint16_t fromPort)>;
    
    ConnectionManager();
    ~ConnectionManager();
    
    void SetConfig(const ConnectionConfig& config);
    void SetCallbacks(ConnectionCallback stateCallback, DataReceivedCallback dataCallback);
    
    bool StartConnection(SOCKET sock, const std::string& remoteIp, uint16_t remotePort);
    void StopConnection();
    
    int SendData(const uint8_t* data, size_t size);
    int SendDataTo(const std::string& ip, uint16_t port, const uint8_t* data, size_t size);
    
    ConnectionState GetState() const;
    ConnectionMode GetMode() const;
    void SetMode(ConnectionMode mode);
    
    void SetRemoteAddress(const std::string& ip, uint16_t port);
    
private:
    ConnectionConfig m_config;
    ConnectionCallback m_stateCallback;
    DataReceivedCallback m_dataCallback;
    
    SOCKET m_socket;
    std::string m_remoteIp;
    uint16_t m_remotePort;
    
    std::atomic<ConnectionState> m_state;
    std::atomic<ConnectionMode> m_mode;
    
    std::thread m_heartbeatThread;
    std::thread m_receiveThread;
    std::atomic<bool> m_running;
    
    std::atomic<int> m_reconnectAttempts;
    std::atomic<int> m_currentReconnectDelay;
    std::atomic<uint64_t> m_lastHeartbeatTime;
    std::atomic<bool> m_heartbeatReceived;
    
    std::mutex m_socketMutex;
    std::mutex m_reconnectMutex;
    
    void HeartbeatLoop();
    void ReceiveLoop();
    void SendHeartbeat();
    bool CheckHeartbeatTimeout();
    void ScheduleReconnect();
    void ResetReconnectState();
    void UpdateState(ConnectionState newState, const std::string& reason);
};

} // namespace NAT
# NAT穿透系统新功能实现计划

## 一、需求概述

用户希望为现有NAT穿透系统添加以下三个新功能：

1. **TCP打洞支持** - 添加TCP协议的NAT穿透能力
2. **IPv6支持** - 添加IPv6网络的NAT穿透支持
3. **加密传输** - 添加数据加密传输功能（使用OpenSSL）

## 二、现有代码结构分析

当前项目结构：
```
Common/
├── SocketHelper.h/cpp      # 基础Socket操作封装（仅IPv4）
├── StunClient.h/cpp        # STUN客户端（仅IPv4）
├── TurnClient.h/cpp        # TURN客户端（仅IPv4）
├── HolePuncher.h/cpp       # UDP打洞模块（仅IPv4）
├── ConnectionManager.h/cpp # 连接状态管理
└── NATTraversal.h/cpp      # 主NAT穿透类
```

## 三、新功能实现计划

### 功能1：TCP打洞支持

#### 设计方案
TCP打洞比UDP复杂，需要：
- 同步打洞机制（双方同时发起连接）
- SYN包发送和状态管理
- 处理连接建立超时

#### 文件修改
- **新增** `TcpHolePuncher.h/cpp` - TCP打洞实现
- **修改** `NATTraversal.h/cpp` - 添加TCP连接模式

#### 实现步骤
1. 创建TcpHolePuncher类，实现TCP打洞算法
2. 支持同步打洞（双方同时向对方公网地址发起连接）
3. 处理SYN包交换和连接建立
4. 集成到NATTraversal主类

---

### 功能2：IPv6支持

#### 设计方案
需要升级现有模块以支持IPv6：
- 更新SocketHelper支持IPv6 socket
- 更新STUN客户端支持IPv6地址
- 更新所有地址结构支持IPv6

#### 文件修改
- **修改** `SocketHelper.h/cpp` - 添加IPv6 socket支持
- **修改** `StunClient.h/cpp` - 支持IPv6 STUN消息
- **修改** `HolePuncher.h/cpp` - 支持IPv6地址
- **修改** `TurnClient.h/cpp` - 支持IPv6中继
- **修改** `ConnectionManager.h/cpp` - 支持IPv6地址

#### 实现步骤
1. 更新SocketHelper添加IPv6相关方法
2. 更新地址结构支持IPv6
3. 更新STUN/TURN客户端支持IPv6协议
4. 更新NATTraversal支持双栈模式

---

### 功能3：加密传输

#### 设计方案
使用OpenSSL库实现DTLS加密：
- 建立DTLS安全通道
- 证书验证和密钥交换
- 加密数据传输

#### 文件修改
- **新增** `CryptoHelper.h/cpp` - 加密工具类
- **修改** `ConnectionManager.h/cpp` - 添加加密传输支持
- **修改** `NATTraversal.h/cpp` - 添加加密配置选项

#### 实现步骤
1. 创建CryptoHelper封装OpenSSL操作
2. 实现DTLS握手和数据加密
3. 集成到连接管理模块
4. 添加加密开关配置

## 四、依赖与风险

### 依赖项
- **OpenSSL库** - 用于加密功能
- 需要配置OpenSSL开发环境

### 风险评估
| 风险 | 描述 | 缓解措施 |
|------|------|----------|
| 复杂度增加 | 同时添加三个功能可能引入bug | 分阶段实现和测试 |
| 性能影响 | 加密会增加CPU开销 | 提供加密开关，允许用户选择 |
| IPv6兼容性 | 部分网络环境不支持IPv6 | 保持IPv4/IPv6双栈支持 |
| OpenSSL版本 | 不同版本API可能不兼容 | 使用稳定版本并做好版本检测 |

## 五、实施顺序

建议按以下顺序实施：

1. **第一阶段**：IPv6支持（基础升级）
2. **第二阶段**：TCP打洞支持（核心功能）
3. **第三阶段**：加密传输（安全增强）

## 六、文件变更清单

| 文件 | 操作 | 说明 |
|------|------|------|
| SocketHelper.h/cpp | 修改 | 添加IPv6支持 |
| StunClient.h/cpp | 修改 | 支持IPv6地址解析 |
| TurnClient.h/cpp | 修改 | 支持IPv6中继 |
| HolePuncher.h/cpp | 修改 | 支持IPv6打洞 |
| TcpHolePuncher.h/cpp | 新增 | TCP打洞实现 |
| CryptoHelper.h/cpp | 新增 | 加密工具类 |
| ConnectionManager.h/cpp | 修改 | 添加加密和IPv6支持 |
| NATTraversal.h/cpp | 修改 | 整合所有新功能 |
| Common.vcxproj | 修改 | 添加新文件和OpenSSL依赖 |

## 七、测试计划

### 单元测试
- IPv6地址解析和socket操作
- TCP打洞连接建立
- 加密/解密功能验证

### 集成测试
- IPv6网络环境下的NAT穿透
- TCP打洞成功率测试
- 加密传输性能测试

---

**计划状态**：待用户确认
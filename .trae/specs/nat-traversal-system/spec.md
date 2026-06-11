# NAT穿透系统 - 产品需求文档

## Overview
- **Summary**: 实现一个支持UDP打洞技术的网络通信系统，集成STUN和TURN协议实现NAT穿透，支持自动NAT类型检测、公网地址获取、P2P直连和中继模式自动切换。
- **Purpose**: 解决处于NAT网络后的设备之间直接通信的问题，实现高效的点对点连接。
- **Target Users**: 需要建立跨NAT网络连接的应用开发者和网络管理员。

## Goals
- 实现完整的STUN协议客户端，兼容RFC 5389标准
- 开发TURN客户端功能，兼容RFC 5766规范
- 设计UDP打洞算法，支持不同NAT类型
- 建立连接状态管理机制，支持自动重连
- P2P通信成功率不低于90%
- 中继模式延迟增加不超过200ms

## Non-Goals (Out of Scope)
- STUN/TURN服务器端实现
- IPv6支持（仅支持IPv4）
- TCP打洞（仅支持UDP）
- 加密传输（可后续扩展）

## Background & Context
- 现有项目已包含基础Socket操作封装（SocketHelper）和消息协议定义（Protocol）
- 目标是在此基础上添加NAT穿透能力
- 需要支持多种NAT类型：锥形NAT、受限锥形NAT、端口受限锥形NAT、对称NAT

## Functional Requirements
- **FR-1**: STUN客户端能够向STUN服务器发送Binding请求并解析响应
- **FR-2**: STUN客户端能够检测NAT类型（锥形/受限/端口受限/对称）
- **FR-3**: TURN客户端能够建立中继连接并通过中继转发数据
- **FR-4**: UDP打洞模块能够根据NAT类型执行相应的打洞策略
- **FR-5**: 连接状态管理模块能够监控连接稳定性并自动重连
- **FR-6**: 系统能够自动选择最优连接路径（P2P优先，中继兜底）

## Non-Functional Requirements
- **NFR-1**: P2P通信成功率 ≥ 90%
- **NFR-2**: 中继模式延迟增加 ≤ 200ms
- **NFR-3**: 打洞超时时间 ≤ 5秒
- **NFR-4**: 重连间隔指数退避，最大间隔 ≤ 30秒

## Constraints
- **Technical**: Windows平台，Winsock API，C++17
- **Dependencies**: 依赖现有SocketHelper模块
- **External**: 需要外部STUN/TURN服务器支持

## Assumptions
- 存在可用的STUN服务器（如stun.l.google.com:19302）
- 存在可用的TURN服务器（需用户配置）
- 网络环境支持UDP通信

## Acceptance Criteria

### AC-1: STUN Binding请求
- **Given**: STUN客户端已初始化，配置了STUN服务器地址
- **When**: 调用GetPublicAddress()方法
- **Then**: 返回包含公网IP和端口的结构体
- **Verification**: `programmatic`

### AC-2: NAT类型检测
- **Given**: STUN客户端已获取公网地址
- **When**: 调用DetectNATType()方法
- **Then**: 返回正确的NAT类型枚举值
- **Verification**: `programmatic`

### AC-3: TURN中继连接
- **Given**: P2P连接失败
- **When**: 系统自动切换至TURN中继模式
- **Then**: 数据通过TURN服务器成功转发
- **Verification**: `programmatic`

### AC-4: UDP打洞成功
- **Given**: 两个客户端都完成STUN探测
- **When**: 执行UDP打洞流程
- **Then**: 建立直接P2P连接
- **Verification**: `programmatic`

### AC-5: 自动重连
- **Given**: 连接中断
- **When**: 检测到连接断开
- **Then**: 自动尝试重连，成功恢复通信
- **Verification**: `programmatic`

### AC-6: 性能指标
- **Given**: 在多种NAT环境下测试
- **When**: 统计通信成功率和延迟
- **Then**: P2P成功率≥90%，中继延迟增加≤200ms
- **Verification**: `human-judgment`

## Open Questions
- [ ] 是否需要支持认证机制（STUN/TURN的Credential机制）
- [ ] 是否需要支持IPv6穿透
- [ ] TURN服务器的配置方式（硬编码/配置文件）
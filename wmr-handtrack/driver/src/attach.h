// attach.h —— 给真实手柄补骨骼组件的接口
#pragma once

// 启动 UDP 监听（端口 9100）
void Attach_StartUdp();

// 每帧调用：扫描真实手柄并更新骨骼
void Attach_RunFrame();

// 查询某只手是否已挂上骨骼
bool Attach_IsAttached( int slot );

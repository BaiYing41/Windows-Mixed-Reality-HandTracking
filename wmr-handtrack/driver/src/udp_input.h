// udp_input.h —— 接收手指弯曲度数据（UDP JSON）
//
// 数据格式兼容 esp32-ir-finger-tracker：
//   双手: {"left": {"curl01": [f,f,f,f]}, "right": {"curl01": [f,f,f,f]}}
//   单手: {"hand": "right", "curl01": [f,f,f,f]}
//
// curl01 是四指（食指/中指/无名指/小指）的弯曲度 0..1。
// 拇指没有数据，用固定值。
#pragma once

// 启动监听线程（默认端口 9100，避开 VRChat OSC 的 9000）
void UdpInput_Start( int port );
void UdpInput_Stop();

// 取某只手的 5 指弯曲度。hand: 0=左 1=右。返回 true 表示数据新鲜（<500ms）
bool UdpInput_GetCurls( int hand, float out[ 5 ] );

// hid_input.h —— 读取 WMR 手柄（玄龙）按键数据
//
// 手柄通过蓝牙连到头显，数据经头显 USB 隧道传到电脑，
// 在 HoloLens Sensors 设备的某个 HID 接口里，封装为 509 字节报告，
// 其中偏移 1 起是 Monado 文档里的 44 字节手柄包：
//   [0] 按键位域   [1..3] 摇杆(12bit)   [4] 扳机
#pragma once

struct HidHandState
{
	bool valid = false;
	float trigger = 0.f;  // 0..1
	float grip = 0.f;     // 0..1（只有按下/松开，这里映射为 0/1）
	float stickX = 0.f;   // -1..1
	float stickY = 0.f;   // -1..1
	bool a = false;
	bool b = false;
	bool stickClick = false;
	bool touchpadTouch = false;   // thumb resting on the touchpad
	bool menu = false;
	bool home = false;   // Windows key -> SteamVR dashboard
};

// 启动后台读取线程
void HidInput_Start();

// 取某只手的按键状态（0=左 1=右）
// 注意：目前只解析一个手柄流，需按报告内容区分左右
HidHandState HidInput_Get( int hand );

// 调试：返回最近一次原始按键字节
unsigned char HidInput_LastButtons();

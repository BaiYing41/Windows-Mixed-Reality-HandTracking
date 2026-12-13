// attach.cpp —— 给已有的真实手柄设备补上骨骼组件（不创建竞争设备）
//
// 原理：
//   IVRProperties::TrackedDeviceToPropertyContainer(deviceIndex)
//     -> 拿到任意设备的属性容器（包括其他驱动的设备）
//   IVRDriverInput::CreateSkeletonComponent(container, ...)
//     -> 在该设备上注册一个骨骼输入组件
//   IVRDriverInput::UpdateSkeletonComponent(handle, ...)
//     -> 每帧写入手指骨骼
//
// 效果：VRChat 用的还是真手柄（按键、摇杆、位置全部正常），
//       但手指骨骼由我们的 UDP 数据驱动 —— 手柄和手追完整共存。
#include "openvr_driver.h"

#include "attach.h"
#include "driverlog.h"
#include "hand_simulation.h"
#include "udp_input.h"

namespace
{
struct HandSlot
{
	bool attached = false;
	vr::PropertyContainerHandle_t container = vr::k_ulInvalidPropertyContainer;
	vr::VRInputComponentHandle_t skeleton = vr::k_ulInvalidInputComponentHandle;
	uint32_t deviceIndex = vr::k_unTrackedDeviceIndexInvalid;
};

HandSlot g_slots[ 2 ]; // 0 = 左手, 1 = 右手
MyHandSimulation g_sim;
int g_tick = 0;
bool g_loggedMissing[ 2 ] = {false, false};

void TryAttachDevice( uint32_t index )
{
	vr::PropertyContainerHandle_t container = vr::VRProperties()->TrackedDeviceToPropertyContainer( index );
	if ( container == vr::k_ulInvalidPropertyContainer )
		return;

	int32_t deviceClass = vr::VRProperties()->GetInt32Property( container, vr::Prop_DeviceClass_Int32 );
	if ( deviceClass != vr::TrackedDeviceClass_Controller )
		return;

	int32_t role = vr::VRProperties()->GetInt32Property( container, vr::Prop_ControllerRoleHint_Int32 );
	int slot = -1;
	if ( role == vr::TrackedControllerRole_LeftHand )
		slot = 0;
	else if ( role == vr::TrackedControllerRole_RightHand )
		slot = 1;
	if ( slot < 0 )
		return;

	HandSlot &s = g_slots[ slot ];
	if ( s.attached && s.deviceIndex == index )
		return;

	vr::VRInputComponentHandle_t handle = vr::k_ulInvalidInputComponentHandle;
	const bool isLeft = ( slot == 0 );
	vr::EVRInputError err = vr::VRDriverInput()->CreateSkeletonComponent(
		container,
		isLeft ? "/input/skeleton/left" : "/input/skeleton/right",
		isLeft ? "/skeleton/hand/left" : "/skeleton/hand/right",
		"/pose/raw",
		vr::VRSkeletalTracking_Full,
		nullptr, 0,
		&handle );

	if ( err != vr::VRInputError_None )
	{
		DriverLog( "attach: CreateSkeletonComponent(device %u, %s) failed: %d",
				   index, isLeft ? "left" : "right", (int)err );
		return;
	}

	s.attached = true;
	s.container = container;
	s.skeleton = handle;
	s.deviceIndex = index;
	g_loggedMissing[ slot ] = false;
	DriverLog( "attach: skeleton added to %s controller (device %u, handle %llu)",
			   isLeft ? "left" : "right", index, (unsigned long long)handle );

	// 打印这个设备实际使用的输入配置和控制器类型（排查用）
	char profilePath[ 512 ] = {};
	vr::VRProperties()->GetStringProperty( container, vr::Prop_InputProfilePath_String, profilePath, sizeof( profilePath ) );
	char ctrlType[ 128 ] = {};
	vr::VRProperties()->GetStringProperty( container, vr::Prop_ControllerType_String, ctrlType, sizeof( ctrlType ) );
	DriverLog( "attach: profile=%s  type=%s", profilePath, ctrlType );

	// 实验：把真实手柄的角色设为 OptOut（让出左右手），仅在标志文件存在时执行
	// 用于验证「我们的模拟设备接管左右手」这条路是否可行
	{
		FILE *flag = nullptr;
		fopen_s( &flag, "C:\\Users\\machenike\\htrack\\optout.txt", "rb" );
		if ( flag )
		{
			fclose( flag );
			int32_t before = vr::VRProperties()->GetInt32Property( container, vr::Prop_ControllerRoleHint_Int32 );
			vr::ETrackedPropertyError e = vr::VRProperties()->SetInt32Property(
				container, vr::Prop_ControllerRoleHint_Int32, vr::TrackedControllerRole_OptOut );
			int32_t after = vr::VRProperties()->GetInt32Property( container, vr::Prop_ControllerRoleHint_Int32 );
			DriverLog( "attach: OPTOUT %s role %d -> (err=%d) now %d",
					   isLeft ? "left" : "right", before, (int)e, after );
		}
	}
}

void UpdateHand( int slot )
{
	HandSlot &s = g_slots[ slot ];
	if ( !s.attached )
		return;

	float curls[ 5 ] = {};
	if ( !UdpInput_GetCurls( slot, curls ) )
		return; // 没有新鲜数据就保持不动

	vr::VRBoneTransform_t transforms[ 31 ];
	g_sim.ComputeSkeletonTransforms(
		slot == 0 ? vr::TrackedControllerRole_LeftHand : vr::TrackedControllerRole_RightHand,
		{ curls[ 0 ], curls[ 1 ], curls[ 2 ], curls[ 3 ], curls[ 4 ] },
		{ 0.f, 0.f, 0.f, 0.f, 0.f },
		transforms );

	vr::VRDriverInput()->UpdateSkeletonComponent( s.skeleton, vr::VRSkeletalMotionRange_WithController, transforms, 31 );
	vr::VRDriverInput()->UpdateSkeletonComponent( s.skeleton, vr::VRSkeletalMotionRange_WithoutController, transforms, 31 );

	// 前几次更新打印返回值，确认组件真的被接受
	static int s_logged[ 2 ] = {0, 0};
	if ( s_logged[ slot ] < 3 )
	{
		vr::EVRInputError e1 = vr::VRDriverInput()->UpdateSkeletonComponent(
			s.skeleton, vr::VRSkeletalMotionRange_WithController, transforms, 31 );
		s_logged[ slot ]++;
		DriverLog( "attach: update %s -> err=%d (curls %.2f %.2f %.2f %.2f)",
				   slot == 0 ? "left" : "right", (int)e1,
				   curls[ 1 ], curls[ 2 ], curls[ 3 ], curls[ 4 ] );
	}
}
} // namespace

void Attach_StartUdp()
{
	UdpInput_Start( 9100 );
}

void Attach_RunFrame()
{
	g_tick++;

	// 每 30 帧扫描一次设备（约 0.3~0.5 秒），开销可忽略
	if ( g_tick % 30 == 1 )
	{
		for ( uint32_t i = 0; i < vr::k_unMaxTrackedDeviceCount; i++ )
		{
			if ( i == vr::k_unTrackedDeviceIndex_Hmd )
				continue;
			TryAttachDevice( i );
		}

		for ( int s = 0; s < 2; s++ )
		{
			if ( !g_slots[ s ].attached && !g_loggedMissing[ s ] && g_tick > 300 )
			{
				DriverLog( "attach: no %s controller found yet", s == 0 ? "left" : "right" );
				g_loggedMissing[ s ] = true;
			}
		}
	}

	UpdateHand( 0 );
	UpdateHand( 1 );
}

bool Attach_IsAttached( int slot )
{
	return slot >= 0 && slot < 2 && g_slots[ slot ].attached;
}

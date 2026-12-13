//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "device_provider.h"

#include <cstring>

#include "attach.h"
#include "driverlog.h"
#include "hid_input.h"
#include "takeover_pose.h"
#include "udp_input.h"

//-----------------------------------------------------------------------------
// Takeover mode: create our own controllers (a skeleton created in Activate is
// visible to applications), forward the physical controller buttons over HID,
// mirror their poses and opt the originals out so VRChat binds to our devices.
//-----------------------------------------------------------------------------
vr::EVRInitError MyDeviceProvider::Init( vr::IVRDriverContext *pDriverContext )
{
	VR_INIT_SERVER_DRIVER_CONTEXT( pDriverContext );

	DriverLog( "fingerattach: init (takeover mode)" );

	Attach_StartUdp();  // finger curls over UDP 9100
	HidInput_Start();   // physical controller buttons over the HMD USB tunnel

	my_left_controller_device_ = std::make_unique< MyControllerDeviceDriver >( vr::TrackedControllerRole_LeftHand );
	my_right_controller_device_ = std::make_unique< MyControllerDeviceDriver >( vr::TrackedControllerRole_RightHand );

	if ( !vr::VRServerDriverHost()->TrackedDeviceAdded( my_left_controller_device_->MyGetSerialNumber().c_str(),
														vr::TrackedDeviceClass_Controller, my_left_controller_device_.get() ) )
	{
		DriverLog( "failed to add left controller" );
		return vr::VRInitError_Driver_Unknown;
	}
	if ( !vr::VRServerDriverHost()->TrackedDeviceAdded( my_right_controller_device_->MyGetSerialNumber().c_str(),
														vr::TrackedDeviceClass_Controller, my_right_controller_device_.get() ) )
	{
		DriverLog( "failed to add right controller" );
		return vr::VRInitError_Driver_Unknown;
	}

	return vr::VRInitError_None;
}

const char *const *MyDeviceProvider::GetInterfaceVersions()
{
	return vr::k_InterfaceVersions;
}

bool MyDeviceProvider::ShouldBlockStandbyMode()
{
	return false;
}

void MyDeviceProvider::RunFrame()
{
	static int tick = 0;
	tick++;

	static uint32_t physIndex[ 2 ] = { vr::k_unTrackedDeviceIndexInvalid, vr::k_unTrackedDeviceIndexInvalid };
	const bool scan = ( tick % 30 == 0 );

	// Scan / opt-out only every 30 frames; pose forwarding runs every frame.
	if ( scan )
	{
		for ( uint32_t i = 1; i < vr::k_unMaxTrackedDeviceCount; i++ )
		{
			vr::PropertyContainerHandle_t c = vr::VRProperties()->TrackedDeviceToPropertyContainer( i );
			if ( c == vr::k_ulInvalidPropertyContainer )
				continue;
			if ( vr::VRProperties()->GetInt32Property( c, vr::Prop_DeviceClass_Int32 ) != vr::TrackedDeviceClass_Controller )
				continue;

			// Never opt out our own devices (serials start with "My").
			char serial[ 128 ] = {};
			vr::VRProperties()->GetStringProperty( c, vr::Prop_SerialNumber_String, serial, sizeof( serial ) );
			if ( strncmp( serial, "My", 2 ) == 0 )
				continue;

			int32_t role = vr::VRProperties()->GetInt32Property( c, vr::Prop_ControllerRoleHint_Int32 );
			if ( role == vr::TrackedControllerRole_LeftHand || role == vr::TrackedControllerRole_RightHand )
			{
				vr::VRProperties()->SetInt32Property( c, vr::Prop_ControllerRoleHint_Int32, vr::TrackedControllerRole_OptOut );
				DriverLog( "takeover: physical controller %u opted out (was role %d)", i, role );
				physIndex[ role == vr::TrackedControllerRole_LeftHand ? 0 : 1 ] = i;
			}
		}
	}

	// Forward the physical controllers' poses to our devices every frame.
	if ( physIndex[ 0 ] != vr::k_unTrackedDeviceIndexInvalid || physIndex[ 1 ] != vr::k_unTrackedDeviceIndexInvalid )
	{
		static vr::TrackedDevicePose_t poses[ vr::k_unMaxTrackedDeviceCount ];
		vr::VRServerDriverHost()->GetRawTrackedDevicePoses( 0.f, poses, vr::k_unMaxTrackedDeviceCount );
		for ( int hand = 0; hand < 2; hand++ )
		{
			uint32_t idx = physIndex[ hand ];
			if ( idx == vr::k_unTrackedDeviceIndexInvalid || idx >= vr::k_unMaxTrackedDeviceCount )
				continue;
			const vr::TrackedDevicePose_t &p = poses[ idx ];
			if ( p.bPoseIsValid && p.eTrackingResult == vr::TrackingResult_Running_OK )
				Takeover_SetPhysicalPose( hand, p.mDeviceToAbsoluteTracking, true );
		}
	}
}

void MyDeviceProvider::EnterStandby()
{
}

void MyDeviceProvider::LeaveStandby()
{
}

void MyDeviceProvider::Cleanup()
{
	my_left_controller_device_ = nullptr;
	my_right_controller_device_ = nullptr;
}

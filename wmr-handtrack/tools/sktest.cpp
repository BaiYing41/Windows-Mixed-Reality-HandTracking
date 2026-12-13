// sktest.cpp 鈥斺€?鐩存帴鏌ヨ SteamVR 鐨勯楠艰緭鍏ワ紝楠岃瘉鎴戜滑娉ㄥ叆鐨勯楠兼槸鍚﹀搴旂敤鍙
#include <openvr.h>
#include <windows.h>
#include <cstdio>
#include <cstring>

static const char *kManifest = "C:\\Users\\machenike\\htrack\\sktest\\sktest_actions.json";

int main()
{
	vr::EVRInitError err = vr::VRInitError_None;
	vr::IVRSystem *sys = vr::VR_Init( &err, vr::VRApplication_Background );
	if ( !sys )
	{
		printf( "VR_Init failed: %d (%s)\n", (int)err, vr::VR_GetVRInitErrorAsEnglishDescription( err ) );
		return 1;
	}
	printf( "VR_Init OK\n" );

	vr::EVRInputError ierr = vr::VRInput()->SetActionManifestPath( kManifest );
	printf( "SetActionManifestPath -> %d\n", (int)ierr );
	if ( ierr != vr::VRInputError_None )
	{
		printf( "  (manifest 璺緞鏃犳晥鎴?JSON 鏈夐敊)\n" );
	}

	vr::VRActionHandle_t left = vr::k_ulInvalidActionHandle;
	vr::VRActionHandle_t right = vr::k_ulInvalidActionHandle;
	ierr = vr::VRInput()->GetActionHandle( "/actions/sktest/in/skeleton_left", &left );
	printf( "GetActionHandle(left) -> %d handle=%llu\n", (int)ierr, (unsigned long long)left );
	ierr = vr::VRInput()->GetActionHandle( "/actions/sktest/in/skeleton_right", &right );
	printf( "GetActionHandle(right) -> %d handle=%llu\n", (int)ierr, (unsigned long long)right );

	for ( int frame = 0; frame < 90; frame++ )
	{
		vr::VRActiveActionSet_t set{};
		set.ulActionSet = vr::k_ulInvalidActionSetHandle;
		vr::VRInput()->GetActionSetHandle( "/actions/sktest", &set.ulActionSet );
		vr::VRInput()->UpdateActionState( &set, sizeof( set ), 1 );

		vr::VRSkeletalSummaryData_t summary{};
		bool summaryOk = vr::VRInput()->GetSkeletalSummaryData( left, vr::VRSummaryType_FromDevice, &summary ) == vr::VRInputError_None;

		vr::VRBoneTransform_t bones[ 31 ];
		uint32_t got = 0;
		vr::EVRInputError be = vr::VRInput()->GetSkeletalBoneData( left, vr::VRSkeletalTransformSpace_Model, vr::VRSkeletalMotionRange_WithController, bones, 31 );

		vr::InputSkeletalActionData_t data{};
		vr::EVRInputError de = vr::VRInput()->GetSkeletalActionData( left, &data, sizeof( data ) );

		if ( frame % 30 == 0 )
		{
			printf( "frame %2d: active=%d  summaryErr=%d  boneErr=%d bones=%u  actionErr=%d active=%d\n",
					frame, (int)data.bActive, (int)summaryOk, (int)be, got, (int)de, (int)data.bActive );
			if ( summaryOk )
			{
				printf( "   finger curls: thumb=%.2f index=%.2f middle=%.2f ring=%.2f pinky=%.2f\n",
						summary.flFingerCurl[ 0 ], summary.flFingerCurl[ 1 ], summary.flFingerCurl[ 2 ],
						summary.flFingerCurl[ 3 ], summary.flFingerCurl[ 4 ] );
			}
		}
		Sleep( 33 );
	}

	vr::VR_Shutdown();
	return 0;
}

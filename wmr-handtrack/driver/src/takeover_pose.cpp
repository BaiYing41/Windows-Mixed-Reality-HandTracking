#include "takeover_pose.h"

#include "openvr_driver.h"

#include <mutex>

namespace
{
std::mutex g_mtx;
vr::HmdMatrix34_t g_pose[ 2 ] = {};
bool g_valid[ 2 ] = { false, false };
} // namespace

void Takeover_SetPhysicalPose( int hand, const vr::HmdMatrix34_t &m, bool valid )
{
	if ( hand < 0 || hand > 1 )
		return;
	std::lock_guard< std::mutex > lock( g_mtx );
	g_pose[ hand ] = m;
	g_valid[ hand ] = valid;
}

bool Takeover_GetPhysicalPose( int hand, vr::HmdMatrix34_t &out )
{
	if ( hand < 0 || hand > 1 )
		return false;
	std::lock_guard< std::mutex > lock( g_mtx );
	if ( !g_valid[ hand ] )
		return false;
	out = g_pose[ hand ];
	return true;
}

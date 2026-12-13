#pragma once
// Pose forwarding: expose an external (physical controller) pose to our device.

namespace vr { struct HmdMatrix34_t; }

// Store the physical controller pose for one hand (0=left, 1=right).
void Takeover_SetPhysicalPose( int hand, const vr::HmdMatrix34_t &m, bool valid );

// Fetch it. Returns false when no physical pose is available yet.
bool Takeover_GetPhysicalPose( int hand, vr::HmdMatrix34_t &out );

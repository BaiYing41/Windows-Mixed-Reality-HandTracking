// hid_input.cpp -- read and decode WMR (Odyssey) controller buttons over the HMD USB tunnel
#include "hid_input.h"
#include "driverlog.h"

#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

namespace
{
std::atomic< bool > g_running{ false };
std::thread g_thread;
std::mutex g_mtx;
HidHandState g_state[ 2 ];
unsigned char g_lastButtons = 0;

// Long-pressing the menu button taps the R key, the shortcut used to open the
// VRChat menu. The message is posted straight to the VRChat window because the
// desktop window usually does not have keyboard focus while in VR.
static void TapKeyR()
{
	// Fill both the virtual key and the scan code, and mark the event as coming
	// from a real device. Applications that read Raw Input (VRChat in VR) tend to
	// ignore synthetic events that only carry a virtual key.
	const WORD vk = 0x52;   // R
	const WORD scan = (WORD)MapVirtualKeyA( vk, MAPVK_VK_TO_VSC );
	INPUT in[ 2 ] = {};
	in[ 0 ].type = INPUT_KEYBOARD;
	in[ 0 ].ki.wVk = vk;
	in[ 0 ].ki.wScan = scan;
	in[ 1 ].type = INPUT_KEYBOARD;
	in[ 1 ].ki.wVk = vk;
	in[ 1 ].ki.wScan = scan;
	in[ 1 ].ki.dwFlags = KEYEVENTF_KEYUP;
	SendInput( 2, in, sizeof( INPUT ) );
}

// Open the HID interface that carries the controller tunnel: the one with the largest report.
HANDLE OpenTunnel( ULONG &reportLen )
{
	GUID guid;
	HidD_GetHidGuid( &guid );
	HDEVINFO info = SetupDiGetClassDevsA( &guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE );
	if ( info == INVALID_HANDLE_VALUE )
		return INVALID_HANDLE_VALUE;

	HANDLE best = INVALID_HANDLE_VALUE;
	ULONG bestLen = 0;

	SP_DEVICE_INTERFACE_DATA ifd{};
	ifd.cbSize = sizeof( ifd );
	for ( DWORD i = 0; SetupDiEnumDeviceInterfaces( info, nullptr, &guid, i, &ifd ); i++ )
	{
		DWORD need = 0;
		SetupDiGetDeviceInterfaceDetailA( info, &ifd, nullptr, 0, &need, nullptr );
		if ( !need )
			continue;
		std::vector< char > buf( need );
		auto *detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_A *)buf.data();
		detail->cbSize = sizeof( SP_DEVICE_INTERFACE_DETAIL_DATA_A );
		if ( !SetupDiGetDeviceInterfaceDetailA( info, &ifd, detail, need, nullptr, nullptr ) )
			continue;

		HANDLE h = CreateFileA( detail->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
								nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr );
		if ( h == INVALID_HANDLE_VALUE )
			continue;

		HIDD_ATTRIBUTES attr{};
		attr.Size = sizeof( attr );
		if ( !HidD_GetAttributes( h, &attr ) || attr.VendorID != 0x045E || attr.ProductID != 0x0659 )
		{
			CloseHandle( h );
			continue;
		}
		PHIDP_PREPARSED_DATA prep = nullptr;
		HIDP_CAPS caps{};
		if ( HidD_GetPreparsedData( h, &prep ) )
		{
			HidP_GetCaps( prep, &caps );
			HidD_FreePreparsedData( prep );
		}
		if ( caps.InputReportByteLength > bestLen )
		{
			if ( best != INVALID_HANDLE_VALUE )
				CloseHandle( best );
			best = h;
			bestLen = caps.InputReportByteLength;
		}
		else
		{
			CloseHandle( h );
		}
	}
	SetupDiDestroyDeviceInfoList( info );
	reportLen = bestLen;
	return best;
}

// Controller packet starts at offset 1 of the 509-byte report (verified by capture).
// byte0 tells which hand: 0x06 = left, 0x0E = right, 0x17 = status message.
// Returns 0 for left, 1 for right, -1 when the report is not a controller packet.
int Decode( const unsigned char *r, ULONG len, HidHandState &out )
{
	if ( len < 45 )
		return -1;

	int hand;
	if ( r[ 0 ] == 0x06 )
		hand = 0;
	else if ( r[ 0 ] == 0x0E )
		hand = 1;
	else
		return -1;

	const unsigned char *p = r + 1;
	unsigned char buttons = p[ 0 ];
	unsigned char b1 = p[ 1 ];
	unsigned char nib = p[ 2 ];
	unsigned char b3 = p[ 3 ];
	unsigned char trig = p[ 4 ];

	int rawX = b1 + ( ( nib & 0x0F ) << 8 );
	int rawY = ( nib >> 4 ) + ( b3 << 4 );

	out.valid = true;
	out.trigger = trig / 255.0f;
	out.stickX = ( rawX - 0x07FF ) / 2047.0f;
	out.stickY = ( rawY - 0x07FF ) / 2047.0f;
	out.stickClick = ( buttons & 0x01 ) != 0;
	out.home = ( buttons & 0x02 ) != 0;   // Windows key -> /input/system/click
	out.menu = false;                     // never drive /input/system (long press = SteamVR recenter)
	out.grip = ( buttons & 0x08 ) ? 1.0f : 0.0f;
	out.a = ( buttons & 0x10 ) != 0;      // trackpad click -> /input/a/click
	out.b = ( buttons & 0x04 ) != 0;
	out.touchpadTouch = ( buttons & 0x40 ) != 0;      // menu button    -> /input/b/click
	return hand;
}

void Loop()
{
	ULONG len = 0;
	HANDLE dev = OpenTunnel( len );
	if ( dev == INVALID_HANDLE_VALUE )
	{
		DriverLog( "hid: controller tunnel not found" );
		return;
	}
	DriverLog( "hid: tunnel opened, report len=%lu", len );

	std::vector< unsigned char > buf( len );
	OVERLAPPED ov{};
	ov.hEvent = CreateEventA( nullptr, TRUE, FALSE, nullptr );

	static unsigned char s_last[ 2 ] = { 0, 0 };

	while ( g_running )
	{
		ResetEvent( ov.hEvent );
		DWORD got = 0;
		if ( !ReadFile( dev, buf.data(), len, &got, &ov ) )
		{
			if ( GetLastError() == ERROR_IO_PENDING )
			{
				if ( WaitForSingleObject( ov.hEvent, 200 ) != WAIT_OBJECT_0 )
				{
					CancelIo( dev );
					continue;
				}
				GetOverlappedResult( dev, &ov, &got, FALSE );
			}
			else
			{
				Sleep( 20 );
				continue;
			}
		}
		if ( got >= 45 )
		{
			HidHandState st;
			int hand = Decode( buf.data(), got, st );
			if ( hand >= 0 )
			{
				// Menu button (0x04): short press = B, long press > 400ms = dashboard (system).
				static unsigned long long menuDown[ 2 ] = { 0, 0 };
				if ( st.b )
				{
					if ( menuDown[ hand ] == 0 )
						menuDown[ hand ] = GetTickCount64();
				}
				else
				{
					menuDown[ hand ] = 0;
				}
				unsigned long long held = menuDown[ hand ] ? ( GetTickCount64() - menuDown[ hand ] ) : 0;
				if ( false && held > 400 )   // long-press disabled
				{
					st.home = true;   // long press -> /input/system/click
					st.b = false;
				}
				else
				{
					st.home = false;
				}
				std::lock_guard< std::mutex > lock( g_mtx );
				// Long-press on the menu button (bit 0x04) taps the R key once.
			{
				static unsigned long long menuDown[ 2 ] = { 0, 0 };
				static bool menuFired[ 2 ] = { false, false };
				bool menuNow = ( buf[ 1 ] & 0x04 ) != 0;
				if ( menuNow )
				{
					if ( menuDown[ hand ] == 0 )
						menuDown[ hand ] = GetTickCount64();
					else if ( !menuFired[ hand ] && GetTickCount64() - menuDown[ hand ] > 600 )
					{
						TapKeyR();
						menuFired[ hand ] = true;
						DriverLog( "menu long-press -> R key (hand %d)", hand );
					}
				}
				else
				{
					menuDown[ hand ] = 0;
					menuFired[ hand ] = false;
				}
			}

			if ( buf[ 1 ] != s_last[ hand ] )
					DriverLog( "BTNCHANGE hand=%d byte=0x%02X", hand, buf[ 1 ] );
				s_last[ hand ] = buf[ 1 ];
				g_state[ hand ] = st;   // each hand gets only its own controller
			}
		}
	}
	CloseHandle( ov.hEvent );
	CloseHandle( dev );
	DriverLog( "hid: stopped" );
}
} // namespace

void HidInput_Start()
{
	if ( g_running )
		return;
	g_running = true;
	g_thread = std::thread( Loop );
}

HidHandState HidInput_Get( int hand )
{
	std::lock_guard< std::mutex > lock( g_mtx );
	if ( hand < 0 || hand > 1 )
		return HidHandState{};
	return g_state[ hand ];
}

unsigned char HidInput_LastButtons()
{
	std::lock_guard< std::mutex > lock( g_mtx );
	return g_lastButtons;
}

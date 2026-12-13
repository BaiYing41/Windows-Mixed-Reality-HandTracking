// udp_input.cpp 闂佺偨鍎查弻锟犲焵?闂佸綊娼ч鍡欌偓鍨哺瀵偊鎮ч崼婵堛偊 UDP 闂佽浜介崕鏌ュ极鐟欏嫮鈻旈幖娣紗閹烘鍑?#include "udp_input.h"
#include "driverlog.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#pragma comment(lib, "ws2_32.lib")

namespace
{
struct SharedState
{
	std::mutex mtx;
	float curl[ 2 ][ 5 ] = {};   // thumb,index,middle,ring,pinky
	long long lastMs[ 2 ] = {0, 0};
	bool has[ 2 ] = {false, false};
};

SharedState g_state;
std::atomic< bool > g_running{false};
std::thread g_thread;
int g_port = 9100;

long long NowMs()
{
	using namespace std::chrono;
	return duration_cast< milliseconds >( system_clock::now().time_since_epoch() ).count();
}

// 婵?p 閻庢鍠掗崑鎾斥攽椤旂⒈鍎愬?"curl01"闂佹寧绋戦惉濂稿礉瑜斿畷銉︽償閵囩増甯″鎼佸箛椤掆偓瀵版捇鏌涘顒佹崳婵?[ 闂佽桨鐒﹀姗€鎮?闂佽桨鐒﹀姗€鎮?... ]
// 闂佺懓鐡ㄩ崝鏇熸叏濞戞瑦浜ら柡鍌涘缁€鈧柣鐔哥懕缁查箖鎮楁禒瀣闁规鍠楅悾閬嶆煛娴ｅ嘲宓嗛柛锝嗘そ閺?=4闂佹寧绋戦¨鈧紒杈ㄧ箖瀵板嫭娼忛銉愭洟寮堕埡鍌涚叆婵?0
int ParseCurl01( const char *p, float out[ 5 ] )
{
	if ( !p )
		return 0;
	const char *key = strstr( p, "\"curl01\"" );
	if ( !key )
		return 0;
	const char *br = strchr( key, '[' );
	if ( !br )
		return 0;
	br++;
	int n = 0;
	while ( n < 5 )
	{
		while ( *br == ' ' || *br == '\t' || *br == '\r' || *br == '\n' )
			br++;
		if ( *br == ']' || *br == 0 )
			break;
		char *end = nullptr;
		double v = strtod( br, &end );
		if ( end == br )
			break;
		float f = (float)v;
		if ( f < 0.f ) f = 0.f;
		if ( f > 1.f ) f = 1.f;
		out[ n++ ] = f;
		br = end;
		while ( *br == ' ' || *br == '\t' || *br == ',' )
			br++;
	}
	return n;
}

void HandlePacket( char *buf, int len )
{
	if ( len <= 0 || len > 4000 )
		return;
	buf[ len < 3999 ? len : 3999 ] = 0;

	float curls[ 5 ] = {};
	bool updated[ 2 ] = {false, false};

	const char *pLeft = strstr( buf, "\"left\"" );
	const char *pRight = strstr( buf, "\"right\"" );

	if ( pLeft || pRight )
	{
		// 闂佸憡鐟ラ張顒佹櫠濠婂牆鍐€闁绘挸娴风涵鈧梺鎸庣⊕閼归箖宕规惔銊ョ妞ゆ劧绱曢惌銈夋煕濮橆剙顏柛?key 婵炴垶鏌ㄩ鍛村箖濡ゅ懎绠?curl01
		if ( pLeft )
		{
			float c[ 5 ] = {};
			if ( ParseCurl01( pLeft, c ) >= 4 )
			{
				std::lock_guard< std::mutex > lock( g_state.mtx );
				memcpy( g_state.curl[ 0 ], c, sizeof( c ) );
				g_state.lastMs[ 0 ] = NowMs();
				g_state.has[ 0 ] = true;
				updated[ 0 ] = true;
			}
		}
		if ( pRight )
		{
			float c[ 5 ] = {};
			if ( ParseCurl01( pRight, c ) >= 4 )
			{
				std::lock_guard< std::mutex > lock( g_state.mtx );
				memcpy( g_state.curl[ 1 ], c, sizeof( c ) );
				g_state.lastMs[ 1 ] = NowMs();
				g_state.has[ 1 ] = true;
				updated[ 1 ] = true;
			}
		}
	}
	else
	{
		// 闂佸憡顨嗗ú妯绘櫠濠婂牆鍐€闁绘挸娴风涵鈧梺鎸庣⊕瀹€绋款焽?"hand" 闁诲孩绋掗〃鍡涱敊瀹€鍕闁告繂瀚悗?		if ( ParseCurl01( buf, curls ) >= 4 )
		{
			int hand = 1;
			const char *h = strstr( buf, "\"hand\"" );
			if ( h )
			{
				const char *q = strchr( h, ':' );
				if ( q )
				{
					const char *v = q + 1;
					while ( *v == ' ' || *v == '"' ) v++;
					if ( ( v[ 0 ] == 'l' || v[ 0 ] == 'L' ) && ( v[ 1 ] == 'e' || v[ 1 ] == 'E' ) )
						hand = 0;
				}
			}
			std::lock_guard< std::mutex > lock( g_state.mtx );
			memcpy( g_state.curl[ hand ], curls, sizeof( curls ) );
			g_state.lastMs[ hand ] = NowMs();
			g_state.has[ hand ] = true;
			updated[ hand ] = true;
		}
	}

	if ( updated[ 0 ] || updated[ 1 ] )
	{
		DriverLog( "udp: L=%.2f %.2f %.2f %.2f  R=%.2f %.2f %.2f %.2f",
				   g_state.curl[ 0 ][ 0 ], g_state.curl[ 0 ][ 1 ], g_state.curl[ 0 ][ 2 ], g_state.curl[ 0 ][ 3 ],
				   g_state.curl[ 1 ][ 0 ], g_state.curl[ 1 ][ 1 ], g_state.curl[ 1 ][ 2 ], g_state.curl[ 1 ][ 3 ] );
	}
}

void RecvLoop()
{
	WSADATA wsa;
	if ( WSAStartup( MAKEWORD( 2, 2 ), &wsa ) != 0 )
	{
		DriverLog( "udp: WSAStartup failed" );
		return;
	}

	SOCKET s = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
	if ( s == INVALID_SOCKET )
	{
		DriverLog( "udp: socket() failed %d", WSAGetLastError() );
		WSACleanup();
		return;
	}

	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_port = htons( (u_short)g_port );
	addr.sin_addr.s_addr = htonl( INADDR_LOOPBACK ); // 闂佸憡鐟禍婵堟暜閹绢喖鐭楁俊銈勭劍閹烽亶鏌?
	if ( bind( s, (sockaddr *)&addr, sizeof( addr ) ) == SOCKET_ERROR )
	{
		DriverLog( "udp: bind(%d) failed %d", g_port, WSAGetLastError() );
		closesocket( s );
		WSACleanup();
		return;
	}

	DWORD timeoutMs = 200;
	setsockopt( s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeoutMs, sizeof( timeoutMs ) );

	DriverLog( "udp: listening on 127.0.0.1:%d", g_port );

	char buf[ 4096 ];
	while ( g_running )
	{
		int n = recv( s, buf, sizeof( buf ) - 1, 0 );
		if ( n > 0 )
			HandlePacket( buf, n );
	}

	closesocket( s );
	WSACleanup();
	DriverLog( "udp: stopped" );
}
} // namespace

void UdpInput_Start( int port )
{
	if ( g_running )
		return;
	g_port = port;
	g_running = true;
	g_thread = std::thread( RecvLoop );
}

void UdpInput_Stop()
{
	g_running = false;
	if ( g_thread.joinable() )
		g_thread.join();
}

bool UdpInput_GetCurls( int hand, float out[ 5 ] )
{
	if ( hand < 0 || hand > 1 )
		return false;

	std::lock_guard< std::mutex > lock( g_state.mtx );
	if ( !g_state.has[ hand ] )
		return false;

	long long age = NowMs() - g_state.lastMs[ hand ];
	if ( age > 500 )
		return false;

	out[ 0 ] = g_state.curl[ hand ][ 0 ];
	out[ 1 ] = g_state.curl[ hand ][ 1 ];
	out[ 2 ] = g_state.curl[ hand ][ 2 ];
	out[ 3 ] = g_state.curl[ hand ][ 3 ];
	out[ 4 ] = g_state.curl[ hand ][ 4 ];
	return true;
}

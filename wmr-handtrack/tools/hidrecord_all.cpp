// hidrecord_all.cpp -- record every HID interface of 045E:0659 simultaneously
// usage: hidrecord_all.exe <seconds> <outPrefix>
// creates <prefix>_0.bin, _1.bin ... (format: magic, len, then frames of uint64 ts + report)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

struct Dev
{
	HANDLE h;
	ULONG len;
	int index;
};

static DWORD WINAPI Worker(LPVOID param)
{
	Dev *d = (Dev *)param;
	char path[512];
	sprintf_s(path, "%s_%d.bin", (const char *)param, 0); // 占位，后面用全局
	return 0;
}

static volatile LONG g_stop = 0;
static std::string g_prefix;
static int g_seconds = 30;

struct Ctx
{
	HANDLE h;
	ULONG len;
	int idx;
};

static DWORD WINAPI RecordThread(LPVOID param)
{
	Ctx *c = (Ctx *)param;
	char path[512];
	sprintf_s(path, "%s_%d.bin", g_prefix.c_str(), c->idx);

	FILE *f = nullptr;
	fopen_s(&f, path, "wb");
	if (!f)
		return 1;
	unsigned magic = 0x52444857, rl = c->len;
	fwrite(&magic, 4, 1, f);
	fwrite(&rl, 4, 1, f);

	std::vector<unsigned char> buf(c->len);
	OVERLAPPED ov{};
	ov.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
	DWORD start = GetTickCount();
	long frames = 0;

	while (!g_stop && (int)(GetTickCount() - start) < g_seconds * 1000)
	{
		ResetEvent(ov.hEvent);
		DWORD got = 0;
		if (!ReadFile(c->h, buf.data(), c->len, &got, &ov))
		{
			if (GetLastError() == ERROR_IO_PENDING)
			{
				if (WaitForSingleObject(ov.hEvent, 200) != WAIT_OBJECT_0)
				{
					CancelIo(c->h);
					continue;
				}
				GetOverlappedResult(c->h, &ov, &got, FALSE);
			}
			else
			{
				Sleep(20);
				continue;
			}
		}
		if (got >= c->len)
		{
			unsigned long long ts = GetTickCount64() - start;
			fwrite(&ts, 8, 1, f);
			fwrite(buf.data(), 1, c->len, f);
			frames++;
		}
	}
	fclose(f);
	CloseHandle(ov.hEvent);
	printf("  interface %d (len %lu): %ld frames -> %s\n", c->idx, c->len, frames, path);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc < 3)
	{
		printf("usage: hidrecord_all.exe <seconds> <outPrefix>\n");
		return 1;
	}
	g_seconds = atoi(argv[1]);
	g_prefix = argv[2];

	GUID hidGuid;
	HidD_GetHidGuid(&hidGuid);
	HDEVINFO devInfo = SetupDiGetClassDevsA(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (devInfo == INVALID_HANDLE_VALUE)
		return 1;

	std::vector<Ctx> ctxs;
	SP_DEVICE_INTERFACE_DATA ifData{};
	ifData.cbSize = sizeof(ifData);
	for (DWORD i = 0; SetupDiEnumDeviceInterfaces(devInfo, nullptr, &hidGuid, i, &ifData); i++)
	{
		DWORD needed = 0;
		SetupDiGetDeviceInterfaceDetailA(devInfo, &ifData, nullptr, 0, &needed, nullptr);
		if (!needed)
			continue;
		std::vector<char> buf(needed);
		auto *detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_A *)buf.data();
		detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
		if (!SetupDiGetDeviceInterfaceDetailA(devInfo, &ifData, detail, needed, nullptr, nullptr))
			continue;

		HANDLE h = CreateFileA(detail->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
							   nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
		if (h == INVALID_HANDLE_VALUE)
			continue;
		HIDD_ATTRIBUTES attr{};
		attr.Size = sizeof(attr);
		if (!HidD_GetAttributes(h, &attr) || attr.VendorID != 0x045E || attr.ProductID != 0x0659)
		{
			CloseHandle(h);
			continue;
		}
		PHIDP_PREPARSED_DATA prep = nullptr;
		HIDP_CAPS caps{};
		if (HidD_GetPreparsedData(h, &prep))
		{
			HidP_GetCaps(prep, &caps);
			HidD_FreePreparsedData(prep);
		}
		Ctx c{};
		c.h = h;
		c.len = caps.InputReportByteLength;
		c.idx = (int)ctxs.size();
		ctxs.push_back(c);
	}
	SetupDiDestroyDeviceInfoList(devInfo);

	if (ctxs.empty())
	{
		printf("no controller found\n");
		return 1;
	}
	printf("recording %zu interfaces for %d s...\n", ctxs.size(), g_seconds);

	std::vector<HANDLE> threads;
	for (auto &c : ctxs)
		threads.push_back(CreateThread(nullptr, 0, RecordThread, &c, 0, nullptr));
	WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, INFINITE);
	for (auto t : threads)
		CloseHandle(t);
	for (auto &c : ctxs)
		CloseHandle(c.h);
	printf("done\n");
	return 0;
}

// hidrecord.cpp -- record WMR controller HID reports to a binary file for offline analysis
//
// Usage:
//   hidrecord.exe <seconds> <outfile>
//
// File format (little endian):
//   uint32 magic = 0x52444857 ("W H D R")
//   uint32 reportLen
//   then repeated:  uint64 tickMs, <reportLen bytes>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <cstdio>
#include <cstring>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

int main(int argc, char **argv)
{
	if (argc < 3)
	{
		printf("usage: hidrecord.exe <seconds> <outfile>\n");
		return 1;
	}
	int seconds = atoi(argv[1]);
	const char *outPath = argv[2];

	GUID hidGuid;
	HidD_GetHidGuid(&hidGuid);
	HDEVINFO devInfo = SetupDiGetClassDevsA(&hidGuid, nullptr, nullptr,
											DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (devInfo == INVALID_HANDLE_VALUE)
	{
		printf("SetupDiGetClassDevs failed\n");
		return 1;
	}

	HANDLE dev = INVALID_HANDLE_VALUE;
	ULONG reportLen = 0;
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

		HANDLE h = CreateFileA(detail->DevicePath, GENERIC_READ,
							   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
							   OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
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
		// 取最大的那个接口（381 字节，含 IMU 和按键）
		if (caps.InputReportByteLength > reportLen)
		{
			if (dev != INVALID_HANDLE_VALUE)
				CloseHandle(dev);
			dev = h;
			reportLen = caps.InputReportByteLength;
		}
		else
		{
			CloseHandle(h);
		}
	}
	SetupDiDestroyDeviceInfoList(devInfo);

	if (dev == INVALID_HANDLE_VALUE || reportLen == 0)
	{
		printf("controller not found\n");
		return 1;
	}
	printf("recording %d s, report len %lu -> %s\n", seconds, reportLen, outPath);

	FILE *f = nullptr;
	fopen_s(&f, outPath, "wb");
	if (!f)
	{
		printf("cannot open output\n");
		return 1;
	}
	unsigned magic = 0x52444857, rl = reportLen;
	fwrite(&magic, 4, 1, f);
	fwrite(&rl, 4, 1, f);

	std::vector<unsigned char> buf(reportLen);
	OVERLAPPED ov{};
	ov.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
	DWORD start = GetTickCount();
	long frames = 0;

	while ((int)(GetTickCount() - start) < seconds * 1000)
	{
		ResetEvent(ov.hEvent);
		DWORD got = 0;
		if (!ReadFile(dev, buf.data(), reportLen, &got, &ov))
		{
			if (GetLastError() == ERROR_IO_PENDING)
			{
				if (WaitForSingleObject(ov.hEvent, 200) != WAIT_OBJECT_0)
				{
					CancelIo(dev);
					continue;
				}
				GetOverlappedResult(dev, &ov, &got, FALSE);
			}
			else
			{
				Sleep(50);
				continue;
			}
		}
		if (got >= reportLen)
		{
			unsigned long long ts = GetTickCount64() - start;
			fwrite(&ts, 8, 1, f);
			fwrite(buf.data(), 1, reportLen, f);
			frames++;
		}
	}
	fclose(f);
	CloseHandle(ov.hEvent);
	CloseHandle(dev);
	printf("saved %ld frames\n", frames);
	return 0;
}

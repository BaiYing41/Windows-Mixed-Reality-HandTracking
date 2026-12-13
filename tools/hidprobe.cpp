// hidprobe.cpp -- enumerate and read raw HID reports of WMR motion controllers (045E:0659)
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
	bool dump = (argc > 1 && strcmp(argv[1], "--dump") == 0);

	GUID hidGuid;
	HidD_GetHidGuid(&hidGuid);

	HDEVINFO devInfo = SetupDiGetClassDevsA(&hidGuid, nullptr, nullptr,
											DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (devInfo == INVALID_HANDLE_VALUE)
	{
		printf("SetupDiGetClassDevs failed %lu\n", GetLastError());
		return 1;
	}

	struct Entry
	{
		HANDLE h;
		USHORT usagePage, usage;
		ULONG inputLen;
	};
	std::vector<Entry> list;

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
		printf("[%zu] usagePage=0x%04X usage=0x%04X  inputReportLen=%u\n",
			   list.size(), caps.UsagePage, caps.Usage, caps.InputReportByteLength);
		list.push_back({h, caps.UsagePage, caps.Usage, caps.InputReportByteLength});
	}
	SetupDiDestroyDeviceInfoList(devInfo);

	printf("\ntotal %zu interfaces of 045E:0659\n", list.size());
	if (!dump)
	{
		for (auto &e : list)
			CloseHandle(e.h);
		return 0;
	}

	printf("\n=== reading raw reports for 6s (press buttons now) ===\n");
	for (auto &e : list)
	{
		printf("\n--- usagePage=0x%04X usage=0x%04X ---\n", e.usagePage, e.usage);
		std::vector<unsigned char> rbuf(e.inputLen ? e.inputLen : 64, 0);
		OVERLAPPED ov{};
		ov.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
		DWORD start = GetTickCount();
		int printed = 0, fails = 0;
		while (GetTickCount() - start < 6000 && printed < 15)
		{
			ResetEvent(ov.hEvent);
			DWORD got = 0;
			BOOL ok = ReadFile(e.h, rbuf.data(), (DWORD)rbuf.size(), &got, &ov);
			if (!ok)
			{
				if (GetLastError() == ERROR_IO_PENDING)
				{
					if (WaitForSingleObject(ov.hEvent, 500) == WAIT_OBJECT_0)
					{
						GetOverlappedResult(e.h, &ov, &got, FALSE);
						ok = TRUE;
					}
					else
					{
						CancelIo(e.h);
						continue;
					}
				}
				else
				{
					if (fails++ < 2)
						printf("  ReadFile failed: %lu\n", GetLastError());
					Sleep(100);
					continue;
				}
			}
			if (ok && got > 0)
			{
				printf("  [%2lu] ", (unsigned long)got);
				for (DWORD k = 0; k < got && k < 20; k++)
					printf("%02X ", rbuf[k]);
				printf("\n");
				printed++;
			}
		}
		printf("  (got %d reports)\n", printed);
		CloseHandle(ov.hEvent);
	}

	for (auto &e : list)
		CloseHandle(e.h);
	return 0;
}

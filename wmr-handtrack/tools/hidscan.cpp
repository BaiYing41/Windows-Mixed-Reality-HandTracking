// hidscan.cpp -- list all HID devices, sample each for a few seconds, report which bytes change
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

static void wideToUtf8(const wchar_t *w, char *out, int n)
{
	WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, nullptr, nullptr);
}

int main(int argc, char **argv)
{
	int secs = argc > 1 ? atoi(argv[1]) : 4;

	GUID guid;
	HidD_GetHidGuid(&guid);
	HDEVINFO info = SetupDiGetClassDevsA(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (info == INVALID_HANDLE_VALUE) { printf("enum failed\n"); return 1; }

	struct Dev { HANDLE h; ULONG len; USHORT vid, pid, up, us; char name[128]; };
	std::vector<Dev> devs;

	SP_DEVICE_INTERFACE_DATA ifd{};
	ifd.cbSize = sizeof(ifd);
	for (DWORD i = 0; SetupDiEnumDeviceInterfaces(info, nullptr, &guid, i, &ifd); i++)
	{
		DWORD need = 0;
		SetupDiGetDeviceInterfaceDetailA(info, &ifd, nullptr, 0, &need, nullptr);
		if (!need) continue;
		std::vector<char> buf(need);
		auto *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_A *)buf.data();
		det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
		if (!SetupDiGetDeviceInterfaceDetailA(info, &ifd, det, need, nullptr, nullptr)) continue;

		HANDLE h = CreateFileA(det->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
							   nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
		if (h == INVALID_HANDLE_VALUE) continue;

		HIDD_ATTRIBUTES a{}; a.Size = sizeof(a);
		if (!HidD_GetAttributes(h, &a)) { CloseHandle(h); continue; }

		PHIDP_PREPARSED_DATA prep = nullptr;
		HIDP_CAPS caps{};
		if (HidD_GetPreparsedData(h, &prep)) { HidP_GetCaps(prep, &caps); HidD_FreePreparsedData(prep); }

		Dev d{}; d.h = h; d.len = caps.InputReportByteLength; d.vid = a.VendorID; d.pid = a.ProductID;
		d.up = caps.UsagePage; d.us = caps.Usage;
		wchar_t prod[128] = {0};
		if (HidD_GetProductString(h, prod, sizeof(prod))) wideToUtf8(prod, d.name, sizeof(d.name));
		else strcpy_s(d.name, "(no name)");
		devs.push_back(d);
	}
	SetupDiDestroyDeviceInfoList(info);

	printf("found %zu HID interfaces\n\n", devs.size());
	for (auto &d : devs)
	{
		printf("[%04X:%04X] up=0x%04X us=0x%04X len=%3lu  %s\n", d.vid, d.pid, d.up, d.us, d.len, d.name);

		if (d.len == 0 || d.len > 4096) { continue; }
		std::vector<unsigned char> rb(d.len);
		OVERLAPPED ov{}; ov.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
		std::vector<std::set<unsigned char>> vals(d.len);
		DWORD start = GetTickCount();
		int reports = 0;
		while ((int)(GetTickCount() - start) < secs * 1000 && reports < 400)
		{
			ResetEvent(ov.hEvent);
			DWORD got = 0;
			BOOL ok = ReadFile(d.h, rb.data(), d.len, &got, &ov);
			if (!ok)
			{
				if (GetLastError() == ERROR_IO_PENDING)
				{
					if (WaitForSingleObject(ov.hEvent, 150) != WAIT_OBJECT_0) { CancelIo(d.h); continue; }
					GetOverlappedResult(d.h, &ov, &got, FALSE);
				}
				else { Sleep(20); continue; }
			}
			if (got > 0)
			{
				for (DWORD k = 0; k < got && k < d.len; k++)
					if (vals[k].size() < 6) vals[k].insert(rb[k]);
				reports++;
			}
		}
		CloseHandle(ov.hEvent);

		printf("    reports in %ds: %d\n", secs, reports);
		int shown = 0;
		for (ULONG k = 0; k < d.len && shown < 8; k++)
		{
			if (vals[k].size() > 1)
			{
				printf("      byte %3lu: ", k);
				for (auto v : vals[k]) printf("%02X ", v);
				printf("\n");
				shown++;
			}
		}
		printf("\n");
	}

	for (auto &d : devs) CloseHandle(d.h);
	return 0;
}

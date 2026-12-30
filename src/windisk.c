// What Windows knows about a disk. When in doubt the disk counts as a system disk, so it is excluded.
// Copyright (c) 2026 Giuseppe Papa
#include "core.h"
#include <winioctl.h>
#include <stdlib.h>

static int volume_disks(const wchar_t *dev, int *num, int max) {
    // Numbers of the disks holding a volume; -1 if unknown
    HANDLE h = CreateFileW(dev, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    char buf[sizeof(VOLUME_DISK_EXTENTS) + 31 * sizeof(DISK_EXTENT)]; DWORD got; int n = -1;
    if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, buf, sizeof buf, &got, NULL)) {
        VOLUME_DISK_EXTENTS *v = (VOLUME_DISK_EXTENTS *)buf;
        for (n = 0; n < (int)v->NumberOfDiskExtents && n < max; n++) num[n] = (int)v->Extents[n].DiskNumber;
    }
    CloseHandle(h);
    return n;
}

static int on_disk(const wchar_t *dev, int number) {        // 1 yes, 0 no, -1 unknown
    int d[32], n = volume_disks(dev, d, 32);
    for (int i = 0; i < n; i++) if (d[i] == number) return 1;
    return n < 1 ? -1 : 0;
}

void windows_disk_info(int number, DiskInfo *d) {
    ZeroMemory(d, sizeof *d);
    d->boot = d->system = 1;
    wchar_t dev[300], win[MAX_PATH], sys[200]; DWORD got;
    fmt(dev, 300, L"\\\\.\\PhysicalDrive%d", number);
    HANDLE h = CreateFileW(dev, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    union { DISK_GEOMETRY_EX g; char b[1024]; } geo;
    union { STORAGE_DEVICE_DESCRIPTOR s; char b[2048]; } q;
    STORAGE_PROPERTY_QUERY query = { StorageDeviceProperty, PropertyStandardQuery, {0} };
    ZeroMemory(&q, sizeof q);
    int ok = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &geo, sizeof geo, &got, NULL)
          && DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, &q, sizeof q - 1, &got, NULL);
    CloseHandle(h);
    if (!ok) return;
    d->found = 1; d->size = geo.g.DiskSize.QuadPart; d->bus = q.s.BusType;
    #define STR(o) wide((o) && (o) < sizeof q ? q.b + (o) : "")
    fmt(d->id, 400, L"%ls|%ls|%ls|%ls", STR(q.s.VendorIdOffset), STR(q.s.ProductIdOffset), STR(q.s.ProductRevisionOffset), STR(q.s.SerialNumberOffset));

    if (GetWindowsDirectoryW(win, MAX_PATH)) {
        fmt(dev, 300, L"\\\\.\\%c:", win[0]);
        d->boot = on_disk(dev, number) != 0;
    }
    DWORD len = sizeof sys;
    if (!RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", L"SystemPartition", RRF_RT_REG_SZ, NULL, sys, &len)) {
        fmt(dev, 300, L"\\\\?\\GLOBALROOT%ls", sys);
        d->system = on_disk(dev, number) != 0;
    }

    HANDLE f = FindFirstVolumeW(dev, 300);
    if (f == INVALID_HANDLE_VALUE) { d->system = 1; return; }
    do {
        wchar_t root[300], fs[64] = L"", paths[300] = L""; size_t n = wcslen(dev);
        fmt(root, 300, L"%ls", dev);
        if (n && dev[n - 1] == '\\') dev[n - 1] = 0;
        if (on_disk(dev, number) != 1) continue;
        GetVolumeInformationW(root, NULL, 0, NULL, NULL, NULL, fs, 64);
        if (!fs[0] || !_wcsicmp(fs, L"RAW")) continue;
        GetVolumePathNamesForVolumeNameW(root, paths, 300, &got);
        size_t u = wcslen(d->volumes);
        fmt(d->volumes + u, 256 - u, L"%ls%ls %ls", u ? L", " : L"", paths[0] ? paths : L"?", fs);
    } while (FindNextVolumeW(f, dev, 300));
    FindVolumeClose(f);
}

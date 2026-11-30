#pragma once

// HIDMaestro controlled-session creation ABI v2. A SwDevice property supplies
// this complete, immutable profile before EvtDeviceAdd publishes HID identity.
// The legacy index/registry profile path remains for older SDK clients only.
#define HM_RUNTIME_PROFILE_MAGIC 0x324D484DU
#define HM_RUNTIME_PROFILE_VERSION 2U
#define HM_RUNTIME_DESCRIPTOR_CAPACITY 4096U
#define HM_RUNTIME_PRODUCT_CHARS 64U

#pragma pack(push, 1)
typedef struct _HM_RUNTIME_PROFILE {
    unsigned long Magic;
    unsigned long Version;
    unsigned short VendorId;
    unsigned short ProductId;
    unsigned short VersionNumber;
    unsigned short InputReportByteLength;
    unsigned long DescriptorSize;
    wchar_t ProductString[HM_RUNTIME_PRODUCT_CHARS];
    unsigned char Descriptor[HM_RUNTIME_DESCRIPTOR_CAPACITY];
} HM_RUNTIME_PROFILE;
#pragma pack(pop)

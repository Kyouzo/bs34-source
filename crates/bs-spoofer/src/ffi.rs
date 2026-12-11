//! Win32 surface used by the spoofer.
//!
//! Hand-declared: the crate is `no_std` and links nothing but the imports the
//! C++ build had. Every signature matches the x64 ABI the detours sit on, so
//! the originals can be called through the same function-pointer types.

#![allow(non_snake_case, non_camel_case_types)]

use core::ffi::{c_char, c_void};

pub type Bool = i32;
pub type Boolean = u8;
pub type Lstatus = i32;
pub type Hresult = i32;
pub type Handle = *mut c_void;

pub const MAX_PATH: usize = 260;

pub const INVALID_HANDLE_VALUE: Handle = -1isize as Handle;
pub const INVALID_FILE_ATTRIBUTES: u32 = 0xFFFF_FFFF;

pub const ERROR_SUCCESS: u32 = 0;
pub const ERROR_INVALID_PARAMETER: u32 = 87;
pub const ERROR_BUFFER_OVERFLOW: u32 = 111;
pub const ERROR_MORE_DATA: u32 = 234;
pub const ERROR_UNSUPPORTED_TYPE: u32 = 1630;

pub const REG_SZ: u32 = 1;
pub const REG_DWORD: u32 = 4;

pub const RRF_RT_REG_SZ: u32 = 0x2;
pub const RRF_RT_REG_DWORD: u32 = 0x10;

// Predefined roots are sign-extended pseudo-handles on x64, exactly like the
// Win32 macros: a bare 0x80000002 would collide with a real mapped address and
// never match the handle a caller passes in.
pub const HKEY_CLASSES_ROOT: Handle = 0xFFFF_FFFF_8000_0000usize as Handle;
pub const HKEY_CURRENT_USER: Handle = 0xFFFF_FFFF_8000_0001usize as Handle;
pub const HKEY_LOCAL_MACHINE: Handle = 0xFFFF_FFFF_8000_0002usize as Handle;
pub const HKEY_USERS: Handle = 0xFFFF_FFFF_8000_0003usize as Handle;
pub const HKEY_PERFORMANCE_DATA: Handle = 0xFFFF_FFFF_8000_0004usize as Handle;
pub const HKEY_CURRENT_CONFIG: Handle = 0xFFFF_FFFF_8000_0005usize as Handle;

pub const KEY_READ: u32 = 0x20019;
pub const KEY_WRITE: u32 = 0x20006;

pub const TOKEN_QUERY: u32 = 0x8;
pub const TOKEN_USER_CLASS: u32 = 1;

pub const FILE_SHARE_READ: u32 = 0x1;
pub const FILE_SHARE_WRITE: u32 = 0x2;
pub const FILE_SHARE_DELETE: u32 = 0x4;
pub const OPEN_EXISTING: u32 = 3;
pub const OPEN_ALWAYS: u32 = 4;
pub const FILE_ATTRIBUTE_NORMAL: u32 = 0x80;
pub const FILE_ATTRIBUTE_DIRECTORY: u32 = 0x10;
pub const FILE_APPEND_DATA: u32 = 0x4;
pub const GENERIC_WRITE: u32 = 0x4000_0000;
pub const DELETE: u32 = 0x0001_0000;
pub const FILE_BEGIN: u32 = 0;
pub const VOLUME_NAME_DOS: u32 = 0;
pub const FILE_NAME_NORMALIZED: u32 = 0;
pub const FILE_DISPOSITION_INFO_CLASS: u32 = 4;
pub const FIND_EX_INFO_BASIC: u32 = 1;
pub const FIND_EX_SEARCH_NAME_MATCH: u32 = 0;
pub const FIND_FIRST_EX_LARGE_FETCH: u32 = 2;

pub const MEM_COMMIT: u32 = 0x1000;
pub const MEM_RESERVE: u32 = 0x2000;
pub const MEM_PRIVATE: u32 = 0x20000;
pub const PAGE_NOACCESS: u32 = 0x01;

pub const CLSCTX_INPROC_SERVER: u32 = 1;
pub const RPC_C_AUTHN_WINNT: u32 = 10;
pub const RPC_C_AUTHZ_NONE: u32 = 0;
pub const RPC_C_AUTHN_LEVEL_CALL: u32 = 3;
pub const RPC_C_IMP_LEVEL_IMPERSONATE: u32 = 3;
pub const EOAC_NONE: u32 = 0;
pub const RPC_E_CHANGED_MODE: Hresult = 0x8001_0106u32 as Hresult;
pub const S_OK: Hresult = 0;
pub const S_FALSE: Hresult = 1;
pub const E_OUTOFMEMORY: Hresult = 0x8007_000Eu32 as Hresult;

pub const VT_EMPTY: u16 = 0;
pub const VT_BSTR: u16 = 8;

pub const BCRYPT_USE_SYSTEM_PREFERRED_RNG: u32 = 2;

pub const IOCTL_STORAGE_QUERY_PROPERTY: u32 = 0x002D_1400;

pub const TBS_SUCCESS: u32 = 0;

pub const DLL_PROCESS_ATTACH: u32 = 1;

#[repr(C)]
pub struct Guid {
    pub data1: u32,
    pub data2: u16,
    pub data3: u16,
    pub data4: [u8; 8],
}

pub const CLSID_WBEM_LOCATOR: Guid = Guid {
    data1: 0x4590_F811,
    data2: 0x1D3A,
    data3: 0x11D0,
    data4: [0x89, 0x1F, 0x00, 0xAA, 0x00, 0x4B, 0x2E, 0x24],
};

pub const IID_IWBEM_LOCATOR: Guid = Guid {
    data1: 0xDC12_A687,
    data2: 0x737F,
    data3: 0x11CF,
    data4: [0x88, 0x4D, 0x00, 0xAA, 0x00, 0x4B, 0x2E, 0x24],
};

pub const IID_IDXGI_FACTORY1: Guid = Guid {
    data1: 0x770A_AE78,
    data2: 0xF26F,
    data3: 0x4DBA,
    data4: [0xA8, 0x29, 0x25, 0x3C, 0x83, 0xD1, 0xB3, 0x87],
};

/// `VARIANT` on x64: 8 bytes of tag, then a 16-byte union, BSTR at offset 8.
/// Only `vt` and `bstrVal` are ever touched.
#[repr(C)]
pub struct Variant {
    pub vt: u16,
    pub reserved1: u16,
    pub reserved2: u16,
    pub reserved3: u16,
    pub bstr_val: *mut u16,
    pub pad: usize,
}

impl Variant {
    pub const fn zeroed() -> Self {
        Self {
            vt: VT_EMPTY,
            reserved1: 0,
            reserved2: 0,
            reserved3: 0,
            bstr_val: core::ptr::null_mut(),
            pad: 0,
        }
    }
}

/// `WIN32_FIND_DATAW`. The three `FILETIME`s are two `u32` halves each: real
/// `FILETIME` is DWORD-aligned, so typing them `u64` would insert 4 bytes of
/// padding and shift `file_name` from offset 44 to 48, making every name read
/// back empty.
#[repr(C)]
pub struct Win32FindDataW {
    pub attributes: u32,
    pub creation_time_low: u32,
    pub creation_time_high: u32,
    pub last_access_time_low: u32,
    pub last_access_time_high: u32,
    pub last_write_time_low: u32,
    pub last_write_time_high: u32,
    pub size_high: u32,
    pub size_low: u32,
    pub reserved0: u32,
    pub reserved1: u32,
    pub file_name: [u16; MAX_PATH],
    pub alternate_name: [u16; 14],
}

impl Win32FindDataW {
    pub const fn zeroed() -> Self {
        Self {
            attributes: 0,
            creation_time_low: 0,
            creation_time_high: 0,
            last_access_time_low: 0,
            last_access_time_high: 0,
            last_write_time_low: 0,
            last_write_time_high: 0,
            size_high: 0,
            size_low: 0,
            reserved0: 0,
            reserved1: 0,
            file_name: [0; MAX_PATH],
            alternate_name: [0; 14],
        }
    }
}

#[repr(C)]
pub struct MemoryBasicInformation {
    pub base_address: *mut c_void,
    pub allocation_base: *mut c_void,
    pub allocation_protect: u32,
    pub allocation_pad: u32,
    pub region_size: usize,
    pub state: u32,
    pub protect: u32,
    pub ty: u32,
    pub pad: u32,
}

impl MemoryBasicInformation {
    pub const fn zeroed() -> Self {
        Self {
            base_address: core::ptr::null_mut(),
            allocation_base: core::ptr::null_mut(),
            allocation_protect: 0,
            allocation_pad: 0,
            region_size: 0,
            state: 0,
            protect: 0,
            ty: 0,
            pad: 0,
        }
    }
}

/// `IP_ADAPTER_INFO` prefix: `Next`, `AddressLength` at 404, `Address` at 408.
#[repr(C)]
pub struct IpAdapterInfo {
    pub next: *mut IpAdapterInfo,
    pub combo_index: u32,
    pub adapter_name: [u8; 260],
    pub description: [u8; 132],
    pub address_length: u32,
    pub address: [u8; 8],
}

/// `DXGI_ADAPTER_DESC`: `Description[128]`, `VendorId` at 256, `DeviceId` 260.
#[repr(C)]
pub struct DxgiAdapterDesc {
    pub description: [u16; 128],
    pub vendor_id: u32,
    pub device_id: u32,
    pub subsys_id: u32,
    pub revision: u32,
    pub dedicated_video_memory: usize,
    pub dedicated_system_memory: usize,
    pub shared_system_memory: usize,
    pub adapter_luid: u64,
}

/// `DXGI_ADAPTER_DESC1` adds `Flags` after the LUID; same leading layout.
#[repr(C)]
pub struct DxgiAdapterDesc1 {
    pub description: [u16; 128],
    pub vendor_id: u32,
    pub device_id: u32,
    pub subsys_id: u32,
    pub revision: u32,
    pub dedicated_video_memory: usize,
    pub dedicated_system_memory: usize,
    pub shared_system_memory: usize,
    pub adapter_luid: u64,
    pub flags: u32,
    pub pad: u32,
}

#[link(name = "kernel32")]
unsafe extern "system" {
    pub fn GetProcessTimes(
        process: Handle,
        creation: *mut u64,
        exit: *mut u64,
        kernel: *mut u64,
        user: *mut u64,
    ) -> Bool;
    pub fn GetSystemTimeAsFileTime(time: *mut u64);
    pub fn GetCurrentProcess() -> Handle;
    pub fn GetCurrentProcessId() -> u32;
    pub fn GetProcessId(process: Handle) -> u32;
    pub fn CreateThread(
        attributes: *mut c_void,
        stack_size: usize,
        start: unsafe extern "system" fn(*mut c_void) -> u32,
        parameter: *mut c_void,
        flags: u32,
        thread_id: *mut u32,
    ) -> Handle;
    pub fn CloseHandle(handle: Handle) -> Bool;
    pub fn AllocConsole() -> Bool;
    pub fn GetStdHandle(std_handle: u32) -> Handle;
    pub fn SetConsoleTitleW(title: *const u16) -> Bool;
    pub fn Sleep(milliseconds: u32);
    pub fn DisableThreadLibraryCalls(module: Handle) -> Bool;
    pub fn GetModuleHandleW(name: *const u16) -> Handle;
    pub fn LoadLibraryW(name: *const u16) -> Handle;
    pub fn GetProcAddress(module: Handle, name: *const c_char) -> *mut c_void;
    pub fn GetTickCount() -> u32;
    pub fn GetLastError() -> u32;
    pub fn SetLastError(code: u32);
    pub fn GetTempPathW(length: u32, buffer: *mut u16) -> u32;
    pub fn CreateFileW(
        path: *const u16,
        access: u32,
        share: u32,
        security: *mut c_void,
        disposition: u32,
        attributes: u32,
        template: Handle,
    ) -> Handle;
    pub fn WriteFile(
        file: Handle,
        buffer: *const u8,
        length: u32,
        written: *mut u32,
        overlapped: *mut c_void,
    ) -> Bool;
    pub fn GetFileAttributesW(path: *const u16) -> u32;
    pub fn GetFileSizeEx(file: Handle, size: *mut i64) -> Bool;
    pub fn WritePrivateProfileStringW(
        section: *const u16,
        key: *const u16,
        value: *const u16,
        path: *const u16,
    ) -> Bool;
    pub fn GetPrivateProfileIntW(
        section: *const u16,
        key: *const u16,
        default: i32,
        path: *const u16,
    ) -> u32;
    pub fn MultiByteToWideChar(
        code_page: u32,
        flags: u32,
        source: *const u8,
        source_len: i32,
        destination: *mut u16,
        destination_len: i32,
    ) -> i32;
    pub fn WideCharToMultiByte(
        code_page: u32,
        flags: u32,
        source: *const u16,
        source_len: i32,
        destination: *mut u8,
        destination_len: i32,
        default_char: *const u8,
        used_default: *mut i32,
    ) -> i32;
    pub fn GetSystemFirmwareTable(
        provider: u32,
        table_id: u32,
        buffer: *mut c_void,
        size: u32,
    ) -> u32;
    pub fn GetProcessHeap() -> Handle;
    pub fn HeapAlloc(heap: Handle, flags: u32, bytes: usize) -> *mut c_void;
    pub fn HeapFree(heap: Handle, flags: u32, memory: *mut c_void) -> Bool;
    pub fn GetFinalPathNameByHandleW(
        file: Handle,
        buffer: *mut u16,
        length: u32,
        flags: u32,
    ) -> u32;
    pub fn DeviceIoControl(
        device: Handle,
        code: u32,
        input: *mut c_void,
        input_size: u32,
        output: *mut c_void,
        output_size: u32,
        returned: *mut u32,
        overlapped: *mut c_void,
    ) -> Bool;
    pub fn ExpandEnvironmentStringsW(source: *const u16, destination: *mut u16, chars: u32) -> u32;
    pub fn FindFirstFileExW(
        pattern: *const u16,
        info_level: u32,
        data: *mut Win32FindDataW,
        search_op: u32,
        filter: *const c_void,
        flags: u32,
    ) -> Handle;
    pub fn FindNextFileW(find: Handle, data: *mut Win32FindDataW) -> Bool;
    pub fn FindClose(find: Handle) -> Bool;
    pub fn RemoveDirectoryW(path: *const u16) -> Bool;
    pub fn DeleteFileW(path: *const u16) -> Bool;
    pub fn SetFileInformationByHandle(
        file: Handle,
        class: u32,
        info: *mut c_void,
        size: u32,
    ) -> Bool;
    pub fn SetFilePointerEx(
        file: Handle,
        distance: i64,
        new_position: *mut i64,
        method: u32,
    ) -> Bool;
    pub fn SetEndOfFile(file: Handle) -> Bool;
    pub fn LocalFree(memory: *mut c_void) -> *mut c_void;
    pub fn VirtualQuery(
        address: *const c_void,
        info: *mut MemoryBasicInformation,
        length: usize,
    ) -> usize;
}

#[link(name = "advapi32")]
unsafe extern "system" {
    pub fn RegOpenKeyExW(
        key: Handle,
        sub_key: *const u16,
        options: u32,
        access: u32,
        result: *mut Handle,
    ) -> Lstatus;
    pub fn RegEnumValueW(
        key: Handle,
        index: u32,
        name: *mut u16,
        name_length: *mut u32,
        reserved: *mut u32,
        ty: *mut u32,
        data: *mut u8,
        data_length: *mut u32,
    ) -> Lstatus;
    pub fn RegDeleteValueW(key: Handle, name: *const u16) -> Lstatus;
    pub fn RegCloseKey(key: Handle) -> Lstatus;
    pub fn RegDeleteTreeW(key: Handle, sub_key: *const u16) -> Lstatus;
    pub fn OpenProcessToken(process: Handle, access: u32, token: *mut Handle) -> Bool;
    pub fn GetTokenInformation(
        token: Handle,
        class: u32,
        info: *mut c_void,
        length: u32,
        needed: *mut u32,
    ) -> Bool;
    pub fn ConvertSidToStringSidW(sid: *mut c_void, string: *mut *mut u16) -> Bool;
}

#[link(name = "iphlpapi")]
unsafe extern "system" {
    pub fn GetAdaptersInfo(info: *mut c_void, size: *mut u32) -> u32;
}

#[link(name = "bcrypt")]
unsafe extern "system" {
    pub fn BCryptGenRandom(algorithm: *mut c_void, buffer: *mut u8, length: u32, flags: u32)
    -> i32;
}

#[link(name = "dxgi")]
unsafe extern "system" {
    pub fn CreateDXGIFactory1(riid: *const Guid, factory: *mut *mut c_void) -> Hresult;
}

#[link(name = "ole32")]
unsafe extern "system" {
    pub fn CoInitializeEx(reserved: *mut c_void, coinit: u32) -> Hresult;
    pub fn CoCreateInstance(
        rclsid: *const Guid,
        outer: *mut c_void,
        context: u32,
        riid: *const Guid,
        result: *mut *mut c_void,
    ) -> Hresult;
    pub fn CoSetProxyBlanket(
        proxy: *mut c_void,
        authn_service: u32,
        authz_service: u32,
        principal: *const u16,
        authn_level: u32,
        impersonation_level: u32,
        auth_info: *mut c_void,
        capabilities: u32,
    ) -> Hresult;
}

#[link(name = "oleaut32")]
unsafe extern "system" {
    pub fn SysAllocString(string: *const u16) -> *mut u16;
    pub fn SysFreeString(string: *mut u16);
    pub fn VariantClear(variant: *mut Variant) -> Hresult;
}

// ---------------------------------------------------------------------------
// Hook targets
// ---------------------------------------------------------------------------
//
// These are never imported: every one is resolved through GetProcAddress so the
// image imports exactly what the C++ build imported. Only the signatures live
// here, so a detour and its original share one type.

pub type RegQueryValueExW_t =
    unsafe extern "system" fn(Handle, *const u16, *mut u32, *mut u32, *mut u8, *mut u32) -> Lstatus;
pub type RegQueryValueExA_t =
    unsafe extern "system" fn(Handle, *const u8, *mut u32, *mut u32, *mut u8, *mut u32) -> Lstatus;
pub type RegGetValueW_t = unsafe extern "system" fn(
    Handle,
    *const u16,
    *const u16,
    u32,
    *mut u32,
    *mut c_void,
    *mut u32,
) -> Lstatus;
pub type RegGetValueA_t = unsafe extern "system" fn(
    Handle,
    *const u8,
    *const u8,
    u32,
    *mut u32,
    *mut c_void,
    *mut u32,
) -> Lstatus;

pub type NtQueryKey_t = unsafe extern "system" fn(Handle, u32, *mut c_void, u32, *mut u32) -> i32;

pub type GetComputerNameW_t = unsafe extern "system" fn(*mut u16, *mut u32) -> Bool;
pub type GetComputerNameA_t = unsafe extern "system" fn(*mut u8, *mut u32) -> Bool;
pub type GetComputerNameExW_t = unsafe extern "system" fn(u32, *mut u16, *mut u32) -> Bool;
pub type GetComputerNameExA_t = unsafe extern "system" fn(u32, *mut u8, *mut u32) -> Bool;
pub type GetUserNameW_t = unsafe extern "system" fn(*mut u16, *mut u32) -> Bool;
pub type GetUserNameA_t = unsafe extern "system" fn(*mut u8, *mut u32) -> Bool;
pub type GetUserNameExW_t = unsafe extern "system" fn(i32, *mut u16, *mut u32) -> Boolean;

pub type GetVolumeInformationW_t = unsafe extern "system" fn(
    *const u16,
    *mut u16,
    u32,
    *mut u32,
    *mut u32,
    *mut u32,
    *mut u16,
    u32,
) -> Bool;
pub type GetVolumeInformationA_t = unsafe extern "system" fn(
    *const u8,
    *mut u8,
    u32,
    *mut u32,
    *mut u32,
    *mut u32,
    *mut u8,
    u32,
) -> Bool;
pub type GetVolumeInformationByHandleW_t = unsafe extern "system" fn(
    Handle,
    *mut u16,
    u32,
    *mut u32,
    *mut u32,
    *mut u32,
    *mut u16,
    u32,
) -> Bool;

pub type GetSystemFirmwareTable_t = unsafe extern "system" fn(u32, u32, *mut c_void, u32) -> u32;

pub type DeviceIoControl_t = unsafe extern "system" fn(
    Handle,
    u32,
    *mut c_void,
    u32,
    *mut c_void,
    u32,
    *mut u32,
    *mut c_void,
) -> Bool;

pub type GetAdaptersInfo_t = unsafe extern "system" fn(*mut c_void, *mut u32) -> u32;
pub type GetAdaptersAddresses_t =
    unsafe extern "system" fn(u32, u32, *mut c_void, *mut c_void, *mut u32) -> u32;
pub type GetIfTable2_t = unsafe extern "system" fn(*mut *mut c_void) -> u32;
pub type GetIfTable2Ex_t = unsafe extern "system" fn(u32, *mut *mut c_void) -> u32;
pub type HidDGetSerialNumberString_t =
    unsafe extern "system" fn(Handle, *mut c_void, u32) -> Boolean;

pub type WmiGet_t = unsafe extern "system" fn(
    *mut c_void,
    *const u16,
    i32,
    *mut Variant,
    *mut i32,
    *mut i32,
) -> Hresult;
pub type DxgiGetDesc_t = unsafe extern "system" fn(*mut c_void, *mut DxgiAdapterDesc) -> Hresult;
pub type DxgiGetDesc1_t = unsafe extern "system" fn(*mut c_void, *mut DxgiAdapterDesc1) -> Hresult;

pub type TbsSubmit_t =
    unsafe extern "system" fn(u32, u32, u32, *const u8, u32, *mut u8, *mut u32) -> u32;
pub type NCryptGetProperty_t =
    unsafe extern "system" fn(*mut c_void, *const u16, *mut u8, u32, *mut u32, u32) -> i32;

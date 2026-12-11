//! COM hooks: WMI property reads and DXGI adapter descriptions.
//!
//! NetBarMgr queries Win32_Processor / Win32_OperatingSystem / Win32_DiskDrive
//! through IWbemServices and reads each row with IWbemClassObject::Get. The
//! vtable is shared by every instance of the class, so hooking the one function
//! pointer covers every query the game runs. DXGI is handled the same way: the
//! adapter vtable is shared, so GetDesc / GetDesc1 are hooked once.

#![allow(non_snake_case)]

use core::ffi::c_void;
use core::sync::atomic::{AtomicBool, AtomicPtr, Ordering};

use crate::ffi::*;
use crate::minhook;
use crate::profile::{PROFILE, profile_active};
use crate::util::*;

/// `IWbemClassObject::Get`, at the slot the C++ build hooked. The SDK header
/// puts Get one slot earlier; keeping the C++ index is deliberate -- it is the
/// address the shipped build detoured, so the port must detour the same one.
const WMI_GET_VTABLE_INDEX: usize = 4;
const DXGI_GET_DESC_VTABLE_INDEX: usize = 8;
const DXGI_GET_DESC1_VTABLE_INDEX: usize = 10;
const DXGI_ENUM_ADAPTERS1_VTABLE_INDEX: usize = 12;

const COM_RELEASE_VTABLE_INDEX: usize = 2;
const WMI_CONNECT_SERVER_VTABLE_INDEX: usize = 3;
const WMI_EXEC_QUERY_VTABLE_INDEX: usize = 20;
const WMI_ENUM_NEXT_VTABLE_INDEX: usize = 4;

const WBEM_FLAG_RETURN_IMMEDIATELY: i32 = 0x10;
const WBEM_FLAG_FORWARD_ONLY: i32 = 0x20;
const WBEM_INFINITE: i32 = -1;

type ComRelease_t = unsafe extern "system" fn(*mut c_void) -> u32;
type WmiConnectServer_t = unsafe extern "system" fn(
    *mut c_void,
    *const u16,
    *const u16,
    *const u16,
    *const u16,
    i32,
    *const u16,
    *mut c_void,
    *mut *mut c_void,
) -> Hresult;
type WmiExecQuery_t = unsafe extern "system" fn(
    *mut c_void,
    *const u16,
    *const u16,
    i32,
    *mut c_void,
    *mut *mut c_void,
) -> Hresult;
type WmiEnumNext_t =
    unsafe extern "system" fn(*mut c_void, i32, u32, *mut *mut c_void, *mut u32) -> Hresult;
type DxgiEnumAdapters1_t = unsafe extern "system" fn(*mut c_void, u32, *mut *mut c_void) -> Hresult;

static ORIGINAL_WMI_GET: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_DXGI_GET_DESC: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_DXGI_GET_DESC1: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());

static WMI_HOOKED: AtomicBool = AtomicBool::new(false);
static DXGI_HOOKED: AtomicBool = AtomicBool::new(false);
static COM_READY: AtomicBool = AtomicBool::new(false);

/// The init thread has no COM apartment, and CoCreateInstance refuses to run
/// without one. Initialise once per thread; RPC_E_CHANGED_MODE means somebody
/// already set a different model, which is fine for creating an in-proc object.
fn ensure_com() -> bool {
    if COM_READY.load(Ordering::Relaxed) {
        return true;
    }
    // SAFETY: plain COM apartment initialisation on the current thread.
    let status = unsafe { CoInitializeEx(core::ptr::null_mut(), 2) }; // COINIT_MULTITHREADED
    if status == S_OK || status == S_FALSE || status == RPC_E_CHANGED_MODE {
        COM_READY.store(true, Ordering::Relaxed);
    }
    COM_READY.load(Ordering::Relaxed)
}

/// Property names collide across WMI classes: SerialNumber is the disk serial on
/// Win32_DiskDrive, the BIOS serial on Win32_BIOS and the Windows product key on
/// Win32_OperatingSystem. The class name is read through the original Get so the
/// replacement is scoped to the class the row actually belongs to.
fn wmi_replacement(cls: *const u16, name: *const u16) -> *const u16 {
    if cls.is_null() || name.is_null() {
        return core::ptr::null();
    }
    let profile = PROFILE.get();

    if wide_eq_ci_str(cls, "Win32_OperatingSystem") {
        if wide_eq_ci_str(name, "SerialNumber") {
            return profile.product_id.as_ptr();
        }
        if wide_eq_ci_str(name, "CSName") {
            return profile.computer_name.as_ptr();
        }
        return core::ptr::null();
    }
    if wide_eq_ci_str(cls, "Win32_DiskDrive") {
        if wide_eq_ci_str(name, "SerialNumber") {
            return profile.disk_serial_w.as_ptr();
        }
        if wide_eq_ci_str(name, "Model") {
            return profile.disk_model_w.as_ptr();
        }
        return core::ptr::null();
    }
    if wide_eq_ci_str(cls, "Win32_ComputerSystemProduct") {
        if wide_eq_ci_str(name, "UUID") {
            return profile.smbios_uuid_text.as_ptr();
        }
        if wide_eq_ci_str(name, "IdentifyingNumber") {
            return profile.smbios_serial_w.as_ptr();
        }
        return core::ptr::null();
    }
    if wide_eq_ci_str(cls, "Win32_BaseBoard") || wide_eq_ci_str(cls, "Win32_BIOS") {
        if wide_eq_ci_str(name, "SerialNumber") {
            return profile.smbios_serial_w.as_ptr();
        }
        return core::ptr::null();
    }
    if wide_eq_ci_str(cls, "Win32_Processor") {
        if wide_eq_ci_str(name, "ProcessorId") {
            return profile.cpu_id.as_ptr();
        }
        return core::ptr::null();
    }
    if wide_eq_ci_str(cls, "Win32_ComputerSystem") {
        if wide_eq_ci_str(name, "Name") {
            return profile.computer_name.as_ptr();
        }
        return core::ptr::null();
    }
    if wide_eq_ci_str(cls, "Win32_NetworkAdapter")
        || wide_eq_ci_str(cls, "Win32_NetworkAdapterConfiguration")
    {
        if wide_eq_ci_str(name, "MACAddress") {
            return profile.mac_text.as_ptr();
        }
        return core::ptr::null();
    }
    core::ptr::null()
}

/// Reads __CLASS through the original vtable slot. Calling the original directly
/// avoids re-entering the detour, and the row's class never gets replaced.
fn wmi_class_name(object: *mut c_void, out: *mut u16, chars: usize) -> bool {
    if object.is_null() || out.is_null() || chars == 0 {
        return false;
    }

    let mut class: Variant = Variant::zeroed();
    let original = original::<WmiGet_t>(&ORIGINAL_WMI_GET);
    // SAFETY: original is the trampoline for this exact vtable slot; the name is
    // a static literal and the variant outlives the call.
    let status = unsafe {
        original(
            object,
            wide!("__CLASS").as_ptr(),
            0,
            &mut class,
            core::ptr::null_mut(),
            core::ptr::null_mut(),
        )
    };
    let ok = succeeded(status) && class.vt == VT_BSTR && !class.bstr_val.is_null();
    if ok {
        // SAFETY: checked above that the variant carries a BSTR.
        copy_wide_trunc(out, chars, class.bstr_val);
    }
    // SAFETY: the variant was initialised by us and filled by COM.
    unsafe { VariantClear(&mut class) };
    ok
}

unsafe extern "system" fn wmi_get_hook(
    object: *mut c_void,
    name: *const u16,
    flags: i32,
    value: *mut Variant,
    ty: *mut i32,
    flavor: *mut i32,
) -> Hresult {
    let original = original::<WmiGet_t>(&ORIGINAL_WMI_GET);
    // SAFETY: MinHook trampoline for the same vtable slot.
    let status = unsafe { original(object, name, flags, value, ty, flavor) };
    if failed(status) || value.is_null() || !profile_active() {
        return status;
    }

    let mut class = [0u16; 64];
    if !wmi_class_name(object, class.as_mut_ptr(), class.len()) {
        return status;
    }

    let replacement = wmi_replacement(class.as_ptr(), name);
    if replacement.is_null() || unsafe { *replacement } == 0 {
        return status;
    }

    // Only string properties are replaced; a numeric or null variant is left
    // alone so the caller's type expectations hold.
    // SAFETY: checked non-null above.
    if unsafe { (*value).vt } != VT_BSTR {
        return status;
    }

    // SAFETY: checked non-null above; the variant is ours to rewrite.
    unsafe {
        VariantClear(value);
        (*value).vt = VT_BSTR;
        (*value).bstr_val = SysAllocString(replacement);
        if (*value).bstr_val.is_null() {
            (*value).vt = VT_EMPTY;
            return E_OUTOFMEMORY;
        }
    }
    status
}

unsafe extern "system" fn dxgi_get_desc_hook(
    adapter: *mut c_void,
    desc: *mut DxgiAdapterDesc,
) -> Hresult {
    let original = original::<DxgiGetDesc_t>(&ORIGINAL_DXGI_GET_DESC);
    // SAFETY: MinHook trampoline for the same vtable slot.
    let status = unsafe { original(adapter, desc) };
    if succeeded(status) && !desc.is_null() && profile_active() {
        let profile = PROFILE.get();
        // SAFETY: checked non-null; the call succeeded so the struct is filled.
        unsafe {
            (*desc).vendor_id = profile.gpu_vendor_id;
            (*desc).device_id = profile.gpu_device_id;
            copy_wide_trunc(
                (*desc).description.as_mut_ptr(),
                128,
                profile.gpu_name.as_ptr(),
            );
        }
    }
    status
}

unsafe extern "system" fn dxgi_get_desc1_hook(
    adapter: *mut c_void,
    desc: *mut DxgiAdapterDesc1,
) -> Hresult {
    let original = original::<DxgiGetDesc1_t>(&ORIGINAL_DXGI_GET_DESC1);
    // SAFETY: MinHook trampoline for the same vtable slot.
    let status = unsafe { original(adapter, desc) };
    if succeeded(status) && !desc.is_null() && profile_active() {
        let profile = PROFILE.get();
        // SAFETY: checked non-null; the call succeeded so the struct is filled.
        unsafe {
            (*desc).vendor_id = profile.gpu_vendor_id;
            (*desc).device_id = profile.gpu_device_id;
            copy_wide_trunc(
                (*desc).description.as_mut_ptr(),
                128,
                profile.gpu_name.as_ptr(),
            );
        }
    }
    status
}

// ---------------------------------------------------------------------------
// vtable discovery
// ---------------------------------------------------------------------------

/// Creates one WMI object, reads its vtable slot (Get) and hooks it. The probe
/// object is released immediately; the hook lives on the shared vtable.
pub fn hook_wmi_vtable() -> bool {
    if WMI_HOOKED.load(Ordering::Relaxed) {
        return true;
    }
    if !ensure_com() {
        return false;
    }

    let mut locator: *mut c_void = core::ptr::null_mut();
    // SAFETY: standard in-proc activation of the WMI locator.
    let status = unsafe {
        CoCreateInstance(
            &CLSID_WBEM_LOCATOR,
            core::ptr::null_mut(),
            CLSCTX_INPROC_SERVER,
            &IID_IWBEM_LOCATOR,
            &mut locator,
        )
    };
    if failed(status) || locator.is_null() {
        return false;
    }

    let mut services: *mut c_void = core::ptr::null_mut();
    // SAFETY: literal is terminated; both BSTRs are allocated and freed here.
    let namespace_path = unsafe { SysAllocString(wide!("ROOT\\CIMV2").as_ptr()) };
    let mut status = if namespace_path.is_null() {
        E_OUTOFMEMORY
    } else {
        let connect = vfn::<WmiConnectServer_t>(locator, WMI_CONNECT_SERVER_VTABLE_INDEX);
        // SAFETY: locator is a live IWbemLocator; optional arguments are null.
        unsafe {
            connect(
                locator,
                namespace_path,
                core::ptr::null(),
                core::ptr::null(),
                core::ptr::null(),
                0,
                core::ptr::null(),
                core::ptr::null_mut(),
                &mut services,
            )
        }
    };
    // SAFETY: both came from SysAllocString / are live COM objects.
    unsafe { SysFreeString(namespace_path) };
    release(locator);
    if failed(status) || services.is_null() {
        return false;
    }

    // SAFETY: live IWbemServices proxy; the blanket settings are the documented
    // ones for an in-proc WMI connection.
    unsafe {
        CoSetProxyBlanket(
            services,
            RPC_C_AUTHN_WINNT,
            RPC_C_AUTHZ_NONE,
            core::ptr::null(),
            RPC_C_AUTHN_LEVEL_CALL,
            RPC_C_IMP_LEVEL_IMPERSONATE,
            core::ptr::null_mut(),
            EOAC_NONE,
        );
    }

    let mut rows: *mut c_void = core::ptr::null_mut();
    // SAFETY: literal BSTRs, both freed below.
    let language = unsafe { SysAllocString(wide!("WQL").as_ptr()) };
    let query = unsafe { SysAllocString(wide!("SELECT * FROM Win32_OperatingSystem").as_ptr()) };
    status = if language.is_null() || query.is_null() {
        E_OUTOFMEMORY
    } else {
        let exec_query = vfn::<WmiExecQuery_t>(services, WMI_EXEC_QUERY_VTABLE_INDEX);
        // SAFETY: services is a live IWbemServices.
        unsafe {
            exec_query(
                services,
                language,
                query,
                WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                core::ptr::null_mut(),
                &mut rows,
            )
        }
    };
    // SAFETY: both are BSTRs allocated above; services is live.
    unsafe {
        SysFreeString(language);
        SysFreeString(query);
    }
    release(services);
    if failed(status) || rows.is_null() {
        return false;
    }

    let mut object: *mut c_void = core::ptr::null_mut();
    let mut fetched = 0u32;
    let next = vfn::<WmiEnumNext_t>(rows, WMI_ENUM_NEXT_VTABLE_INDEX);
    // SAFETY: rows is a live IEnumWbemClassObject.
    status = unsafe { next(rows, WBEM_INFINITE, 1, &mut object, &mut fetched) };
    release(rows);
    if failed(status) || object.is_null() || fetched == 0 {
        if !object.is_null() {
            release(object);
        }
        return false;
    }

    // SAFETY: a live COM object's first word is its vtable; the slot index is the
    // interface's Get.
    let vtable = unsafe { *(object as *const *const *mut c_void) };
    // SAFETY: the slot index is inside the interface's vtable.
    let target = unsafe { *vtable.add(WMI_GET_VTABLE_INDEX) };
    release(object);

    if !minhook::create(
        target,
        wmi_get_hook as *const () as *mut c_void,
        &ORIGINAL_WMI_GET,
    ) {
        return false;
    }

    WMI_HOOKED.store(true, Ordering::Relaxed);
    log!("wmi: IWbemClassObject::Get hooked");
    true
}

pub fn hook_dxgi_vtables() -> bool {
    if DXGI_HOOKED.load(Ordering::Relaxed) {
        return true;
    }

    let mut factory: *mut c_void = core::ptr::null_mut();
    // SAFETY: standard DXGI factory creation.
    let status = unsafe { CreateDXGIFactory1(&IID_IDXGI_FACTORY1, &mut factory) };
    if failed(status) || factory.is_null() {
        return false;
    }

    let mut adapter: *mut c_void = core::ptr::null_mut();
    let enum_adapters1 = vfn::<DxgiEnumAdapters1_t>(factory, DXGI_ENUM_ADAPTERS1_VTABLE_INDEX);
    // SAFETY: factory is a live IDXGIFactory1.
    let status = unsafe { enum_adapters1(factory, 0, &mut adapter) };
    release(factory);
    if failed(status) || adapter.is_null() {
        return false;
    }

    // SAFETY: a live COM object's first word is its vtable.
    let vtable = unsafe { *(adapter as *const *const *mut c_void) };
    // SAFETY: both slots belong to the interface IDXGIAdapter1 derives from.
    let get_desc = unsafe { *vtable.add(DXGI_GET_DESC_VTABLE_INDEX) };
    // SAFETY: same vtable, one slot further.
    let get_desc1 = unsafe { *vtable.add(DXGI_GET_DESC1_VTABLE_INDEX) };
    release(adapter);

    let mut ok = true;
    if !minhook::create(
        get_desc,
        dxgi_get_desc_hook as *const () as *mut c_void,
        &ORIGINAL_DXGI_GET_DESC,
    ) {
        ok = false;
    }
    if !minhook::create(
        get_desc1,
        dxgi_get_desc1_hook as *const () as *mut c_void,
        &ORIGINAL_DXGI_GET_DESC1,
    ) {
        ok = false;
    }

    DXGI_HOOKED.store(ok, Ordering::Relaxed);
    if ok {
        log!("dxgi: GetDesc/GetDesc1 hooked");
    }
    ok
}

fn release(object: *mut c_void) {
    if object.is_null() {
        return;
    }
    let release_fn = vfn::<ComRelease_t>(object, COM_RELEASE_VTABLE_INDEX);
    // SAFETY: object is a live COM interface pointer.
    unsafe { release_fn(object) };
}

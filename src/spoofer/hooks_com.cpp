// COM hooks: WMI property reads and DXGI adapter descriptions.
//
// NetBarMgr queries Win32_Processor / Win32_OperatingSystem / Win32_DiskDrive
// through IWbemServices and reads each row with IWbemClassObject::Get. The
// vtable is shared by every instance of the class, so hooking the one function
// pointer covers every query the game runs. DXGI is handled the same way: the
// adapter vtable is shared, so GetDesc / GetDesc1 are hooked once.

#include "spoofer.hpp"

#include <MinHook.h>
#include <dxgi1_2.h>
#include <wbemidl.h>

#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "wbemuuid.lib")

namespace bs::spoofer
{

    namespace
    {

        using WmiGet_t = HRESULT(STDMETHODCALLTYPE *)(IWbemClassObject *, LPCWSTR, LONG, VARIANT *, CIMTYPE *,
                                                      LONG *);
        using DxgiGetDesc_t = HRESULT(STDMETHODCALLTYPE *)(IDXGIAdapter *, DXGI_ADAPTER_DESC *);
        using DxgiGetDesc1_t = HRESULT(STDMETHODCALLTYPE *)(IDXGIAdapter1 *, DXGI_ADAPTER_DESC1 *);

        WmiGet_t original_wmi_get = nullptr;
        DxgiGetDesc_t original_dxgi_get_desc = nullptr;
        DxgiGetDesc1_t original_dxgi_get_desc1 = nullptr;

        bool g_wmi_hooked = false;
        bool g_dxgi_hooked = false;
        bool g_com_ready = false;

        // The init thread has no COM apartment, and CoCreateInstance refuses to run
        // without one. Initialise once per thread; RPC_E_CHANGED_MODE means somebody
        // already set a different model, which is fine for creating an in-proc object.
        bool ensure_com()
        {
            if (g_com_ready)
                return true;
            const HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (status == S_OK || status == S_FALSE || status == RPC_E_CHANGED_MODE)
            {
                g_com_ready = true;
            }
            return g_com_ready;
        }

        // Property names collide across WMI classes: SerialNumber is the disk serial on
        // Win32_DiskDrive, the BIOS serial on Win32_BIOS and the Windows product key on
        // Win32_OperatingSystem. The class name is read through the original Get so the
        // replacement is scoped to the class the row actually belongs to.
        const wchar_t *wmi_replacement(const wchar_t *cls, const wchar_t *name)
        {
            if (!cls || !name)
                return nullptr;

            if (_wcsicmp(cls, L"Win32_OperatingSystem") == 0)
            {
                if (_wcsicmp(name, L"SerialNumber") == 0)
                    return g_profile.product_id;
                if (_wcsicmp(name, L"CSName") == 0)
                    return g_profile.computer_name;
                return nullptr;
            }
            if (_wcsicmp(cls, L"Win32_DiskDrive") == 0)
            {
                if (_wcsicmp(name, L"SerialNumber") == 0)
                    return g_profile.disk_serial_w;
                if (_wcsicmp(name, L"Model") == 0)
                    return g_profile.disk_model_w;
                return nullptr;
            }
            if (_wcsicmp(cls, L"Win32_ComputerSystemProduct") == 0)
            {
                if (_wcsicmp(name, L"UUID") == 0)
                    return g_profile.smbios_uuid_text;
                if (_wcsicmp(name, L"IdentifyingNumber") == 0)
                    return g_profile.smbios_serial_w;
                return nullptr;
            }
            if (_wcsicmp(cls, L"Win32_BaseBoard") == 0 || _wcsicmp(cls, L"Win32_BIOS") == 0)
            {
                if (_wcsicmp(name, L"SerialNumber") == 0)
                    return g_profile.smbios_serial_w;
                return nullptr;
            }
            if (_wcsicmp(cls, L"Win32_Processor") == 0)
            {
                if (_wcsicmp(name, L"ProcessorId") == 0)
                    return g_profile.cpu_id;
                return nullptr;
            }
            if (_wcsicmp(cls, L"Win32_ComputerSystem") == 0)
            {
                if (_wcsicmp(name, L"Name") == 0)
                    return g_profile.computer_name;
                return nullptr;
            }
            if (_wcsicmp(cls, L"Win32_NetworkAdapter") == 0 ||
                _wcsicmp(cls, L"Win32_NetworkAdapterConfiguration") == 0)
            {
                if (_wcsicmp(name, L"MACAddress") == 0)
                    return g_profile.mac_text;
                return nullptr;
            }
            return nullptr;
        }

        // Reads __CLASS through the original vtable slot. Calling the original directly
        // avoids re-entering the detour, and the row's class never gets replaced.
        bool wmi_class_name(IWbemClassObject *self, wchar_t *out, size_t chars)
        {
            if (!self || !out || chars == 0)
                return false;

            VARIANT cls;
            VariantInit(&cls);
            const HRESULT status = original_wmi_get(self, L"__CLASS", 0, &cls, nullptr, nullptr);
            bool ok = SUCCEEDED(status) && cls.vt == VT_BSTR && cls.bstrVal;
            if (ok)
            {
                wcsncpy_s(out, chars, cls.bstrVal, _TRUNCATE);
            }
            VariantClear(&cls);
            return ok;
        }

        HRESULT STDMETHODCALLTYPE WmiGet_hook(IWbemClassObject *self, LPCWSTR name, LONG flags,
                                              VARIANT *value, CIMTYPE *type, LONG *flavor)
        {
            const HRESULT status = original_wmi_get(self, name, flags, value, type, flavor);
            if (FAILED(status) || !value || !profile_active())
                return status;

            wchar_t cls[64]{};
            if (!wmi_class_name(self, cls, std::size(cls)))
                return status;

            const wchar_t *replacement = wmi_replacement(cls, name);
            if (!replacement || replacement[0] == 0)
                return status;

            // Only string properties are replaced; a numeric or null variant is left
            // alone so the caller's type expectations hold.
            if (value->vt != VT_BSTR)
                return status;

            VariantClear(value);
            value->vt = VT_BSTR;
            value->bstrVal = SysAllocString(replacement);
            if (!value->bstrVal)
            {
                value->vt = VT_EMPTY;
                return E_OUTOFMEMORY;
            }
            return status;
        }

        HRESULT STDMETHODCALLTYPE DxgiGetDesc_hook(IDXGIAdapter *self, DXGI_ADAPTER_DESC *desc)
        {
            const HRESULT status = original_dxgi_get_desc(self, desc);
            if (SUCCEEDED(status) && desc && profile_active())
            {
                desc->VendorId = g_profile.gpu_vendor_id;
                desc->DeviceId = g_profile.gpu_device_id;
                wcsncpy_s(desc->Description, 128, g_profile.gpu_name, _TRUNCATE);
            }
            return status;
        }

        HRESULT STDMETHODCALLTYPE DxgiGetDesc1_hook(IDXGIAdapter1 *self, DXGI_ADAPTER_DESC1 *desc)
        {
            const HRESULT status = original_dxgi_get_desc1(self, desc);
            if (SUCCEEDED(status) && desc && profile_active())
            {
                desc->VendorId = g_profile.gpu_vendor_id;
                desc->DeviceId = g_profile.gpu_device_id;
                wcsncpy_s(desc->Description, 128, g_profile.gpu_name, _TRUNCATE);
            }
            return status;
        }

        // Creates one WMI object, reads its vtable slot 4 (Get) and hooks it. The
        // probe object is released immediately; the hook lives on the shared vtable.
    } // namespace

    bool hook_wmi_vtable()
    {
        if (g_wmi_hooked)
            return true;
        if (!ensure_com())
            return false;

        IWbemLocator *locator = nullptr;
        if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_IWbemLocator, reinterpret_cast<void **>(&locator))) ||
            !locator)
        {
            return false;
        }

        IWbemServices *services = nullptr;
        BSTR namespace_path = SysAllocString(L"ROOT\\CIMV2");
        HRESULT status = namespace_path
                             ? locator->ConnectServer(namespace_path, nullptr, nullptr, nullptr, 0,
                                                      nullptr, nullptr, &services)
                             : E_OUTOFMEMORY;
        SysFreeString(namespace_path);
        locator->Release();
        if (FAILED(status) || !services)
            return false;

        CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                          RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);

        IEnumWbemClassObject *rows = nullptr;
        BSTR language = SysAllocString(L"WQL");
        BSTR query = SysAllocString(L"SELECT * FROM Win32_OperatingSystem");
        status = (language && query)
                     ? services->ExecQuery(language, query,
                                           WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                           nullptr, &rows)
                     : E_OUTOFMEMORY;
        SysFreeString(language);
        SysFreeString(query);
        services->Release();
        if (FAILED(status) || !rows)
            return false;

        IWbemClassObject *object = nullptr;
        ULONG fetched = 0;
        status = rows->Next(WBEM_INFINITE, 1, &object, &fetched);
        rows->Release();
        if (FAILED(status) || !object || fetched == 0)
        {
            if (object)
                object->Release();
            return false;
        }

        void **vtable = *reinterpret_cast<void ***>(object);
        LPVOID target = vtable[4]; // IWbemClassObject::Get
        object->Release();

        if (MH_CreateHook(target, reinterpret_cast<LPVOID>(&WmiGet_hook),
                          reinterpret_cast<LPVOID *>(&original_wmi_get)) != MH_OK)
        {
            return false;
        }

        g_wmi_hooked = true;
        log_line("wmi: IWbemClassObject::Get hooked");
        return true;
    }

    bool hook_dxgi_vtables()
    {
        if (g_dxgi_hooked)
            return true;

        IDXGIFactory1 *factory = nullptr;
        if (FAILED(CreateDXGIFactory1(IID_IDXGIFactory1, reinterpret_cast<void **>(&factory))) ||
            !factory)
        {
            return false;
        }

        IDXGIAdapter1 *adapter = nullptr;
        const HRESULT status = factory->EnumAdapters1(0, &adapter);
        factory->Release();
        if (FAILED(status) || !adapter)
            return false;

        void **vtable = *reinterpret_cast<void ***>(adapter);
        LPVOID get_desc = vtable[8];   // IDXGIAdapter::GetDesc
        LPVOID get_desc1 = vtable[10]; // IDXGIAdapter1::GetDesc1
        adapter->Release();

        bool ok = true;
        if (MH_CreateHook(get_desc, reinterpret_cast<LPVOID>(&DxgiGetDesc_hook),
                          reinterpret_cast<LPVOID *>(&original_dxgi_get_desc)) != MH_OK)
        {
            ok = false;
        }
        if (MH_CreateHook(get_desc1, reinterpret_cast<LPVOID>(&DxgiGetDesc1_hook),
                          reinterpret_cast<LPVOID *>(&original_dxgi_get_desc1)) != MH_OK)
        {
            ok = false;
        }

        g_dxgi_hooked = ok;
        if (ok)
            log_line("dxgi: GetDesc/GetDesc1 hooked");
        return ok;
    }

    int install_com_hooks()
    {
        // The vtables only exist once COM and DXGI are up, so this is a best-effort
        // attempt here; the init thread retries until both succeed.
        const bool wmi = hook_wmi_vtable();
        const bool dxgi = hook_dxgi_vtables();
        log_line("com hooks: wmi=%d dxgi=%d", wmi ? 1 : 0, dxgi ? 1 : 0);
        return (wmi ? 1 : 0) + (dxgi ? 1 : 0);
    }

} // namespace bs::spoofer

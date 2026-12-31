// Which GPU the window renders on, and its name. Laptops with two GPUs hand programs to the
// integrated one unless asked. Linux: NVIDIA's PRIME render offload is asked for through its
// environment variables before sokol loads GL. Windows: the exports in gpu_exports.c (built
// into each executable: a DLL's would not count) ask the NVIDIA and AMD drivers. The name comes from
// the GL renderer string or, on D3D11, the DXGI adapter.
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   // RTLD_DEFAULT (dlfcn.h) under strict C11, as on Ubuntu 22.04
#endif
#include "eb_platform.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool dedicated = true;
static char gpu_name[256];

void RLC_UseDedicatedGpu(bool on) { dedicated = on; }

#if defined(_WIN32)
#define COBJMACROS
#include <windows.h>
#if defined(SOKOL_D3D11)
#include <d3d11.h>
#include <dxgi.h>
#endif

void rlc_gpu_prepare(void) {}   // the exports are fixed at build time (gpu_exports.c)

#if defined(SOKOL_D3D11)
const char *RLC_GpuName(void) {
    if (gpu_name[0]) return gpu_name;
    static const GUID iid_dxgi_device = { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } };
    ID3D11Device *dev = (ID3D11Device *)sg_d3d11_device();
    if (!dev) return "";
    IDXGIDevice *dxgi = NULL;
    if (FAILED(ID3D11Device_QueryInterface(dev, &iid_dxgi_device, (void **)&dxgi)) || !dxgi) return "";
    IDXGIAdapter *adapter = NULL;
    if (SUCCEEDED(IDXGIDevice_GetAdapter(dxgi, &adapter)) && adapter) {
        DXGI_ADAPTER_DESC desc;
        if (SUCCEEDED(IDXGIAdapter_GetDesc(adapter, &desc)))
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, gpu_name, (int)sizeof gpu_name, NULL, NULL);
        IDXGIAdapter_Release(adapter);
    }
    IDXGIDevice_Release(dxgi);
    return gpu_name;
}
#else   // OpenGL on Windows: opengl32.dll exports glGetString
const char *RLC_GpuName(void) {
    if (gpu_name[0]) return gpu_name;
    typedef const unsigned char *(__stdcall *get_string_fn)(unsigned);
    HMODULE gl = GetModuleHandleA("opengl32.dll");
    get_string_fn get_string = gl ? (get_string_fn)(void *)GetProcAddress(gl, "glGetString") : NULL;
    const char *r = get_string ? (const char *)get_string(0x1F01) : NULL;   // GL_RENDERER
    if (r) snprintf(gpu_name, sizeof gpu_name, "%s", r);
    return gpu_name;
}
#endif
#else
#include <dirent.h>
#include <dlfcn.h>

// True when the NVIDIA kernel driver has a GPU (not just leftover libraries)
static bool nvidia_gpu_present(void) {
    DIR *d = opendir("/proc/driver/nvidia/gpus");
    if (!d) return false;
    bool any = false;
    for (struct dirent *e; (e = readdir(d)); ) if (e->d_name[0] != '.') any = true;
    closedir(d);
    return any;
}

void rlc_gpu_prepare(void) {
    const char *want = getenv("EB_GPU");            // "default": leave the choice to the system
    if (want && (!strcmp(want, "default") || !strcmp(want, "integrated"))) dedicated = false;
    if (!dedicated || getenv("__NV_PRIME_RENDER_OFFLOAD") || getenv("__GLX_VENDOR_LIBRARY_NAME")) return;
    if (!nvidia_gpu_present()) return;
    void *lib = dlopen("libGLX_nvidia.so.0", RTLD_LAZY);
    if (!lib) return;                               // no NVIDIA GLX driver: start as usual
    dlclose(lib);
    setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
    setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);
    setenv("__VK_LAYER_NV_optimus", "NVIDIA_only", 0);
}

const char *RLC_GpuName(void) {
    if (gpu_name[0]) return gpu_name;
    typedef const unsigned char *(*get_string_fn)(unsigned);
    get_string_fn get_string = (get_string_fn)dlsym(RTLD_DEFAULT, "glGetString");   // sokol loaded libGL globally
    if (!get_string) return "";
    const char *r = (const char *)get_string(0x1F01);       // GL_RENDERER
    if (r) snprintf(gpu_name, sizeof gpu_name, "%s", r);
    return gpu_name;
}
#endif

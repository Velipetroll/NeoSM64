#if defined(_WIN32) && defined(WAPI_SDL2) && defined(RAPI_GL33)

#ifndef WIN32_LEAN_AND_MEAN
# define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
# define COBJMACROS
#endif
#ifndef CINTERFACE
# define CINTERFACE
#endif

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_opengl_glext.h>

#include <stdio.h>
#include <string.h>

#include "dxgi_present.h"
#include "gfx.h"

/* WGL_NV_DX_interop / WGL_NV_DX_interop2 constants & function signatures */
#ifndef WGL_ACCESS_READ_ONLY_NV
# define WGL_ACCESS_READ_ONLY_NV     0x0000
#endif
#ifndef WGL_ACCESS_READ_WRITE_NV
# define WGL_ACCESS_READ_WRITE_NV    0x0001
#endif
#ifndef WGL_ACCESS_WRITE_DISCARD_NV
# define WGL_ACCESS_WRITE_DISCARD_NV 0x0002
#endif

typedef HANDLE (WINAPI *PFNWGLDXOPENDEVICENVPROC)(void *dxDevice);
typedef BOOL   (WINAPI *PFNWGLDXCLOSEDEVICENVPROC)(HANDLE hDevice);
typedef HANDLE (WINAPI *PFNWGLDXREGISTEROBJECTNVPROC)(HANDLE hDevice, void *dxObject, GLuint name, GLenum type, GLenum access);
typedef BOOL   (WINAPI *PFNWGLDXUNREGISTEROBJECTNVPROC)(HANDLE hDevice, HANDLE hObject);
typedef BOOL   (WINAPI *PFNWGLDXLOCKOBJECTSNVPROC)(HANDLE hDevice, GLint count, HANDLE *hObjects);
typedef BOOL   (WINAPI *PFNWGLDXUNLOCKOBJECTSNVPROC)(HANDLE hDevice, GLint count, HANDLE *hObjects);

static PFNWGLDXOPENDEVICENVPROC       pfn_wglDXOpenDeviceNV = NULL;
static PFNWGLDXCLOSEDEVICENVPROC      pfn_wglDXCloseDeviceNV = NULL;
static PFNWGLDXREGISTEROBJECTNVPROC   pfn_wglDXRegisterObjectNV = NULL;
static PFNWGLDXUNREGISTEROBJECTNVPROC pfn_wglDXUnregisterObjectNV = NULL;
static PFNWGLDXLOCKOBJECTSNVPROC      pfn_wglDXLockObjectsNV = NULL;
static PFNWGLDXUNLOCKOBJECTSNVPROC    pfn_wglDXUnlockObjectsNV = NULL;

/* GL FBO/RBO entry points loaded via SDL_GL_GetProcAddress */
static PFNGLGENFRAMEBUFFERSPROC         pfn_dx_glGenFramebuffers = NULL;
static PFNGLDELETEFRAMEBUFFERSPROC      pfn_dx_glDeleteFramebuffers = NULL;
static PFNGLBINDFRAMEBUFFERPROC         pfn_dx_glBindFramebuffer = NULL;
static PFNGLGENRENDERBUFFERSPROC        pfn_dx_glGenRenderbuffers = NULL;
static PFNGLDELETERENDERBUFFERSPROC     pfn_dx_glDeleteRenderbuffers = NULL;
static PFNGLBINDRENDERBUFFERPROC        pfn_dx_glBindRenderbuffer = NULL;
static PFNGLRENDERBUFFERSTORAGEPROC     pfn_dx_glRenderbufferStorage = NULL;
static PFNGLFRAMEBUFFERRENDERBUFFERPROC pfn_dx_glFramebufferRenderbuffer = NULL;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC  pfn_dx_glCheckFramebufferStatus = NULL;

/* Local IIDs to avoid requiring dxguid */
static const GUID kIID_IDXGIDevice      = {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}};
static const GUID kIID_IDXGIFactory2    = {0x50c83a1c, 0xe072, 0x4c48, {0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0}};
static const GUID kIID_IDXGIFactory5    = {0x7632e1f5, 0xee65, 0x4dca, {0x87, 0xfd, 0x84, 0xcd, 0x75, 0xf8, 0x83, 0x8d}};
static const GUID kIID_ID3D11Texture2D  = {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};

typedef HRESULT (WINAPI *PFN_D3D11_CREATE_DEVICE)(
    IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
    const D3D_FEATURE_LEVEL *, UINT, UINT,
    ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);

static struct {
    bool active;
    bool allow_tearing;
    bool locked;
    uint32_t width;
    uint32_t height;
    UINT swap_flags;

    HMODULE d3d11_mod;
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGISwapChain1 *swapchain;
    ID3D11Texture2D *backbuffer;
    ID3D11Texture2D *interop_tex;

    HANDLE interop_dev;
    HANDLE interop_obj;

    GLuint gl_fbo;
    GLuint gl_color_rbo;
    GLuint gl_depth_rbo;
} s_dx;

static bool load_interop_procs(void) {
    pfn_wglDXOpenDeviceNV       = (PFNWGLDXOPENDEVICENVPROC)SDL_GL_GetProcAddress("wglDXOpenDeviceNV");
    pfn_wglDXCloseDeviceNV      = (PFNWGLDXCLOSEDEVICENVPROC)SDL_GL_GetProcAddress("wglDXCloseDeviceNV");
    pfn_wglDXRegisterObjectNV   = (PFNWGLDXREGISTEROBJECTNVPROC)SDL_GL_GetProcAddress("wglDXRegisterObjectNV");
    pfn_wglDXUnregisterObjectNV = (PFNWGLDXUNREGISTEROBJECTNVPROC)SDL_GL_GetProcAddress("wglDXUnregisterObjectNV");
    pfn_wglDXLockObjectsNV      = (PFNWGLDXLOCKOBJECTSNVPROC)SDL_GL_GetProcAddress("wglDXLockObjectsNV");
    pfn_wglDXUnlockObjectsNV    = (PFNWGLDXUNLOCKOBJECTSNVPROC)SDL_GL_GetProcAddress("wglDXUnlockObjectsNV");

    pfn_dx_glGenFramebuffers         = (PFNGLGENFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glGenFramebuffers");
    pfn_dx_glDeleteFramebuffers      = (PFNGLDELETEFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteFramebuffers");
    pfn_dx_glBindFramebuffer         = (PFNGLBINDFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBindFramebuffer");
    pfn_dx_glGenRenderbuffers        = (PFNGLGENRENDERBUFFERSPROC)SDL_GL_GetProcAddress("glGenRenderbuffers");
    pfn_dx_glDeleteRenderbuffers     = (PFNGLDELETERENDERBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteRenderbuffers");
    pfn_dx_glBindRenderbuffer        = (PFNGLBINDRENDERBUFFERPROC)SDL_GL_GetProcAddress("glBindRenderbuffer");
    pfn_dx_glRenderbufferStorage     = (PFNGLRENDERBUFFERSTORAGEPROC)SDL_GL_GetProcAddress("glRenderbufferStorage");
    pfn_dx_glFramebufferRenderbuffer = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)SDL_GL_GetProcAddress("glFramebufferRenderbuffer");
    pfn_dx_glCheckFramebufferStatus  = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)SDL_GL_GetProcAddress("glCheckFramebufferStatus");

    return pfn_wglDXOpenDeviceNV && pfn_wglDXCloseDeviceNV &&
           pfn_wglDXRegisterObjectNV && pfn_wglDXUnregisterObjectNV &&
           pfn_wglDXLockObjectsNV && pfn_wglDXUnlockObjectsNV &&
           pfn_dx_glGenFramebuffers && pfn_dx_glDeleteFramebuffers &&
           pfn_dx_glBindFramebuffer && pfn_dx_glGenRenderbuffers &&
           pfn_dx_glDeleteRenderbuffers && pfn_dx_glBindRenderbuffer &&
           pfn_dx_glRenderbufferStorage && pfn_dx_glFramebufferRenderbuffer &&
           pfn_dx_glCheckFramebufferStatus;
}

static void release_targets(void) {
    if (s_dx.locked && s_dx.interop_dev && s_dx.interop_obj) {
        pfn_dx_glBindFramebuffer(GL_FRAMEBUFFER, 0);
        pfn_wglDXUnlockObjectsNV(s_dx.interop_dev, 1, &s_dx.interop_obj);
        s_dx.locked = false;
    }
    if (s_dx.interop_obj && s_dx.interop_dev) {
        pfn_wglDXUnregisterObjectNV(s_dx.interop_dev, s_dx.interop_obj);
        s_dx.interop_obj = NULL;
    }
    if (s_dx.gl_fbo) {
        pfn_dx_glDeleteFramebuffers(1, &s_dx.gl_fbo);
        s_dx.gl_fbo = 0;
    }
    if (s_dx.gl_color_rbo) {
        pfn_dx_glDeleteRenderbuffers(1, &s_dx.gl_color_rbo);
        s_dx.gl_color_rbo = 0;
    }
    if (s_dx.gl_depth_rbo) {
        pfn_dx_glDeleteRenderbuffers(1, &s_dx.gl_depth_rbo);
        s_dx.gl_depth_rbo = 0;
    }
    if (s_dx.interop_tex) {
        ID3D11Texture2D_Release(s_dx.interop_tex);
        s_dx.interop_tex = NULL;
    }
    if (s_dx.backbuffer) {
        ID3D11Texture2D_Release(s_dx.backbuffer);
        s_dx.backbuffer = NULL;
    }
}

static bool create_targets(uint32_t width, uint32_t height) {
    if (width == 0) width = 1;
    if (height == 0) height = 1;

    HRESULT hr = IDXGISwapChain1_GetBuffer(s_dx.swapchain, 0, &kIID_ID3D11Texture2D,
                                           (void **)&s_dx.backbuffer);
    if (FAILED(hr) || !s_dx.backbuffer) {
        return false;
    }

    D3D11_TEXTURE2D_DESC tdesc;
    memset(&tdesc, 0, sizeof(tdesc));
    tdesc.Width = width;
    tdesc.Height = height;
    tdesc.MipLevels = 1;
    tdesc.ArraySize = 1;
    tdesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    tdesc.SampleDesc.Count = 1;
    tdesc.SampleDesc.Quality = 0;
    tdesc.Usage = D3D11_USAGE_DEFAULT;
    tdesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    hr = ID3D11Device_CreateTexture2D(s_dx.device, &tdesc, NULL, &s_dx.interop_tex);
    if (FAILED(hr) || !s_dx.interop_tex) {
        release_targets();
        return false;
    }

    pfn_dx_glGenRenderbuffers(1, &s_dx.gl_color_rbo);
    s_dx.interop_obj = pfn_wglDXRegisterObjectNV(s_dx.interop_dev, s_dx.interop_tex,
                                                 s_dx.gl_color_rbo, GL_RENDERBUFFER,
                                                 WGL_ACCESS_WRITE_DISCARD_NV);
    if (!s_dx.interop_obj) {
        release_targets();
        return false;
    }

    pfn_dx_glGenRenderbuffers(1, &s_dx.gl_depth_rbo);
    pfn_dx_glBindRenderbuffer(GL_RENDERBUFFER, s_dx.gl_depth_rbo);
    pfn_dx_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24,
                                 (GLsizei)width, (GLsizei)height);
    pfn_dx_glBindRenderbuffer(GL_RENDERBUFFER, 0);

    if (!pfn_wglDXLockObjectsNV(s_dx.interop_dev, 1, &s_dx.interop_obj)) {
        release_targets();
        return false;
    }
    s_dx.locked = true;

    pfn_dx_glGenFramebuffers(1, &s_dx.gl_fbo);
    pfn_dx_glBindFramebuffer(GL_FRAMEBUFFER, s_dx.gl_fbo);
    pfn_dx_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                     GL_RENDERBUFFER, s_dx.gl_color_rbo);
    pfn_dx_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                     GL_RENDERBUFFER, s_dx.gl_depth_rbo);

    GLenum status = pfn_dx_glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        pfn_dx_glBindFramebuffer(GL_FRAMEBUFFER, 0);
        release_targets();
        return false;
    }

    s_dx.width = width;
    s_dx.height = height;
    return true;
}

bool dxgi_present_init(SDL_Window *wnd, uint32_t width, uint32_t height) {
    memset(&s_dx, 0, sizeof(s_dx));
    if (!wnd) return false;
    if (!load_interop_procs()) return false;

    SDL_SysWMinfo wmi;
    SDL_VERSION(&wmi.version);
    if (!SDL_GetWindowWMInfo(wnd, &wmi)) return false;
    HWND hwnd = wmi.info.win.window;
    if (!hwnd) return false;

    s_dx.d3d11_mod = LoadLibraryA("d3d11.dll");
    if (!s_dx.d3d11_mod) return false;
    PFN_D3D11_CREATE_DEVICE pfnCreateDev =
        (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(s_dx.d3d11_mod, "D3D11CreateDevice");
    if (!pfnCreateDev) {
        dxgi_present_shutdown();
        return false;
    }

    D3D_FEATURE_LEVEL fl_req[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL fl_got = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = pfnCreateDev(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
                              fl_req, 2, D3D11_SDK_VERSION,
                              &s_dx.device, &fl_got, &s_dx.context);
    if (FAILED(hr)) {
        hr = pfnCreateDev(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
                          &fl_req[1], 1, D3D11_SDK_VERSION,
                          &s_dx.device, &fl_got, &s_dx.context);
    }
    if (FAILED(hr) || !s_dx.device || !s_dx.context) {
        dxgi_present_shutdown();
        return false;
    }

    IDXGIDevice *dxgi_dev = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory2 *factory2 = NULL;
    IDXGIFactory5 *factory5 = NULL;

    hr = ID3D11Device_QueryInterface(s_dx.device, &kIID_IDXGIDevice, (void **)&dxgi_dev);
    if (FAILED(hr) || !dxgi_dev) { dxgi_present_shutdown(); return false; }

    hr = IDXGIDevice_GetAdapter(dxgi_dev, &adapter);
    IDXGIDevice_Release(dxgi_dev);
    if (FAILED(hr) || !adapter) { dxgi_present_shutdown(); return false; }

    hr = IDXGIAdapter_GetParent(adapter, &kIID_IDXGIFactory2, (void **)&factory2);
    IDXGIAdapter_Release(adapter);
    if (FAILED(hr) || !factory2) { dxgi_present_shutdown(); return false; }

    BOOL tearing = FALSE;
    if (SUCCEEDED(IDXGIFactory2_QueryInterface(factory2, &kIID_IDXGIFactory5, (void **)&factory5)) && factory5) {
        if (FAILED(IDXGIFactory5_CheckFeatureSupport(factory5, DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                     &tearing, sizeof(tearing)))) {
            tearing = FALSE;
        }
        IDXGIFactory5_Release(factory5);
    }
    s_dx.allow_tearing = (tearing == TRUE);
    s_dx.swap_flags = s_dx.allow_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;

    DXGI_SWAP_CHAIN_DESC1 scd;
    memset(&scd, 0, sizeof(scd));
    scd.Width = width ? width : 1;
    scd.Height = height ? height : 1;
    scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.Stereo = FALSE;
    scd.SampleDesc.Count = 1;
    scd.SampleDesc.Quality = 0;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 3;
    scd.Scaling = DXGI_SCALING_STRETCH;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    scd.Flags = s_dx.swap_flags;

    hr = IDXGIFactory2_CreateSwapChainForHwnd(factory2, (IUnknown *)s_dx.device, hwnd,
                                              &scd, NULL, NULL, &s_dx.swapchain);
    if (SUCCEEDED(hr)) {
        IDXGIFactory2_MakeWindowAssociation(factory2, hwnd, DXGI_MWA_NO_ALT_ENTER);
    }
    IDXGIFactory2_Release(factory2);
    if (FAILED(hr) || !s_dx.swapchain) {
        dxgi_present_shutdown();
        return false;
    }

    s_dx.interop_dev = pfn_wglDXOpenDeviceNV(s_dx.device);
    if (!s_dx.interop_dev) {
        dxgi_present_shutdown();
        return false;
    }

    if (!create_targets(scd.Width, scd.Height)) {
        dxgi_present_shutdown();
        return false;
    }

    s_dx.active = true;
    return true;
}

bool dxgi_present_resize(uint32_t width, uint32_t height) {
    if (!s_dx.active) return false;
    if (width == 0 || height == 0) return true;
    if (width == s_dx.width && height == s_dx.height) return true;

    release_targets();
    ID3D11DeviceContext_Flush(s_dx.context);
    HRESULT hr = IDXGISwapChain1_ResizeBuffers(s_dx.swapchain, 3, width, height,
                                               DXGI_FORMAT_R8G8B8A8_UNORM, s_dx.swap_flags);
    if (FAILED(hr)) {
        dxgi_present_shutdown();
        return false;
    }
    if (!create_targets(width, height)) {
        dxgi_present_shutdown();
        return false;
    }
    return true;
}

bool dxgi_present_active(void) {
    return s_dx.active;
}

uint32_t dxgi_present_get_fbo(void) {
    return (uint32_t)s_dx.gl_fbo;
}

bool dxgi_present_has_tearing(void) {
    return s_dx.allow_tearing;
}

void dxgi_present_swap(bool vsync) {
    if (!s_dx.active) return;

    pfn_dx_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (s_dx.locked) {
        pfn_wglDXUnlockObjectsNV(s_dx.interop_dev, 1, &s_dx.interop_obj);
        s_dx.locked = false;
    }

    ID3D11DeviceContext_CopyResource(s_dx.context,
                                     (ID3D11Resource *)s_dx.backbuffer,
                                     (ID3D11Resource *)s_dx.interop_tex);

    UINT sync_interval = vsync ? 1u : 0u;
    UINT flags = (!vsync && s_dx.allow_tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
    IDXGISwapChain1_Present(s_dx.swapchain, sync_interval, flags);

    if (pfn_wglDXLockObjectsNV(s_dx.interop_dev, 1, &s_dx.interop_obj)) {
        s_dx.locked = true;
        pfn_dx_glBindFramebuffer(GL_FRAMEBUFFER, s_dx.gl_fbo);
    }
}

void dxgi_present_shutdown(void) {
    release_targets();
    if (s_dx.interop_dev && pfn_wglDXCloseDeviceNV) {
        pfn_wglDXCloseDeviceNV(s_dx.interop_dev);
        s_dx.interop_dev = NULL;
    }
    if (s_dx.swapchain) {
        IDXGISwapChain1_Release(s_dx.swapchain);
        s_dx.swapchain = NULL;
    }
    if (s_dx.context) {
        ID3D11DeviceContext_Release(s_dx.context);
        s_dx.context = NULL;
    }
    if (s_dx.device) {
        ID3D11Device_Release(s_dx.device);
        s_dx.device = NULL;
    }
    if (s_dx.d3d11_mod) {
        FreeLibrary(s_dx.d3d11_mod);
        s_dx.d3d11_mod = NULL;
    }
    s_dx.active = false;
    s_dx.allow_tearing = false;
}

#endif /* _WIN32 && WAPI_SDL2 && RAPI_GL33 */

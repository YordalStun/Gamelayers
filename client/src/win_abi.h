#pragma once
// Windows Runtime ABI declarations that MinGW-w64's headers leave out.
// Layouts and IIDs are fixed by Windows (Windows.Graphics.Capture, process loopback audio).
#include <windows.h>
#include <inspectable.h>
#include <d3d11.h>
#include <dxgi.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <roapi.h>
#include <winstring.h>

namespace gl::abi {

using boolean_t = unsigned char;
struct SizeInt32 { int32_t Width; int32_t Height; };
struct TimeSpan { int64_t Duration; };  // 100 ns units
struct EventToken { int64_t value; };
enum DirectXPixelFormat : int32_t { R16G16B16A16Float = 10, B8G8R8A8UIntNormalized = 87 };

// IUnknown-based interop for creating a capture item from a window handle.
MIDL_INTERFACE("3628E81B-3CAC-4C60-B7F4-23CE0E0C3356")
IGraphicsCaptureItemInterop : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE CreateForWindow(HWND window, REFIID riid, void** result) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateForMonitor(HMONITOR monitor, REFIID riid, void** result) = 0;
};

// Gives the DXGI surface behind a WinRT IDirect3DSurface.
MIDL_INTERFACE("A9B3D012-3DF2-4EE3-B8D1-8695F457D3C1")
IDirect3DDxgiInterfaceAccess : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetInterface(REFIID iid, void** p) = 0;
};

MIDL_INTERFACE("A37624AB-8D5F-4650-9D3E-9EAE3D9BC670")
IDirect3DDevice : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Trim() = 0;
};

MIDL_INTERFACE("0BF4A146-13C1-4694-BEE3-7ABF15EAF586")
IDirect3DSurface : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_Description(void* value) = 0;
};

MIDL_INTERFACE("79C3F95B-31F7-4EC2-A464-632EF5D30760")
IGraphicsCaptureItem : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_DisplayName(HSTRING* value) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Size(SizeInt32* value) = 0;
  virtual HRESULT STDMETHODCALLTYPE add_Closed(IUnknown* handler, EventToken* token) = 0;
  virtual HRESULT STDMETHODCALLTYPE remove_Closed(EventToken token) = 0;
};

MIDL_INTERFACE("FA50C623-38DA-4B32-ACF3-FA9734AD800E")
IDirect3D11CaptureFrame : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_Surface(IDirect3DSurface** value) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_SystemRelativeTime(TimeSpan* value) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ContentSize(SizeInt32* value) = 0;
};

MIDL_INTERFACE("814E42A9-F70F-4AD7-939B-FDDCC6EB880D")
IGraphicsCaptureSession : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE StartCapture() = 0;
};

MIDL_INTERFACE("2C39AE40-7D2E-5044-804E-8B6799D4CF9E")
IGraphicsCaptureSession2 : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_IsCursorCaptureEnabled(boolean_t* value) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_IsCursorCaptureEnabled(boolean_t value) = 0;
};

MIDL_INTERFACE("F2CDD966-22AE-5EA1-9596-3A289344C3BE")
IGraphicsCaptureSession3 : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_IsBorderRequired(boolean_t* value) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_IsBorderRequired(boolean_t value) = 0;
};

MIDL_INTERFACE("2224A540-5974-49AA-B232-0882536F4CB5")
IGraphicsCaptureSessionStatics : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE IsSupported(boolean_t* result) = 0;
};

MIDL_INTERFACE("24EB6D22-1975-422E-82E7-780DBD8DDF24")
IDirect3D11CaptureFramePool : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Recreate(IDirect3DDevice* device, DirectXPixelFormat fmt, int32_t buffers, SizeInt32 size) = 0;
  virtual HRESULT STDMETHODCALLTYPE TryGetNextFrame(IDirect3D11CaptureFrame** result) = 0;
  virtual HRESULT STDMETHODCALLTYPE add_FrameArrived(IUnknown* handler, EventToken* token) = 0;
  virtual HRESULT STDMETHODCALLTYPE remove_FrameArrived(EventToken token) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateCaptureSession(IGraphicsCaptureItem* item, IGraphicsCaptureSession** result) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_DispatcherQueue(IInspectable** value) = 0;
};

MIDL_INTERFACE("589B103F-6BBC-5DF5-A991-02E28B3B66D5")
IDirect3D11CaptureFramePoolStatics2 : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE CreateFreeThreaded(IDirect3DDevice* device, DirectXPixelFormat fmt, int32_t buffers,
                                                       SizeInt32 size, IDirect3D11CaptureFramePool** result) = 0;
};

MIDL_INTERFACE("30D5A829-7FA4-4026-83BB-D75BAE4EA99E")
IClosable : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};

// ---- process loopback audio (Windows 10 2004+)
enum AUDIOCLIENT_ACTIVATION_TYPE { AUDIOCLIENT_ACTIVATION_TYPE_DEFAULT = 0, AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK = 1 };
enum PROCESS_LOOPBACK_MODE { PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE = 0, PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE = 1 };
struct AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS { DWORD TargetProcessId; PROCESS_LOOPBACK_MODE ProcessLoopbackMode; };
struct AUDIOCLIENT_ACTIVATION_PARAMS {
  AUDIOCLIENT_ACTIVATION_TYPE ActivationType;
  union { AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS ProcessLoopbackParams; };
};
constexpr const wchar_t* VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK = L"VAD\\Process_Loopback";

}  // namespace gl::abi

extern "C" {
HRESULT WINAPI CreateDirect3D11DeviceFromDXGIDevice(IDXGIDevice* dxgiDevice, IInspectable** graphicsDevice);
}

#ifdef __CRT_UUID_DECL
__CRT_UUID_DECL(gl::abi::IGraphicsCaptureItemInterop, 0x3628E81B, 0x3CAC, 0x4C60, 0xB7, 0xF4, 0x23, 0xCE, 0x0E, 0x0C, 0x33, 0x56)
__CRT_UUID_DECL(gl::abi::IDirect3DDxgiInterfaceAccess, 0xA9B3D012, 0x3DF2, 0x4EE3, 0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1)
__CRT_UUID_DECL(gl::abi::IDirect3DDevice, 0xA37624AB, 0x8D5F, 0x4650, 0x9D, 0x3E, 0x9E, 0xAE, 0x3D, 0x9B, 0xC6, 0x70)
__CRT_UUID_DECL(gl::abi::IDirect3DSurface, 0x0BF4A146, 0x13C1, 0x4694, 0xBE, 0xE3, 0x7A, 0xBF, 0x15, 0xEA, 0xF5, 0x86)
__CRT_UUID_DECL(gl::abi::IGraphicsCaptureItem, 0x79C3F95B, 0x31F7, 0x4EC2, 0xA4, 0x64, 0x63, 0x2E, 0xF5, 0xD3, 0x07, 0x60)
__CRT_UUID_DECL(gl::abi::IDirect3D11CaptureFrame, 0xFA50C623, 0x38DA, 0x4B32, 0xAC, 0xF3, 0xFA, 0x97, 0x34, 0xAD, 0x80, 0x0E)
__CRT_UUID_DECL(gl::abi::IGraphicsCaptureSession, 0x814E42A9, 0xF70F, 0x4AD7, 0x93, 0x9B, 0xFD, 0xDC, 0xC6, 0xEB, 0x88, 0x0D)
__CRT_UUID_DECL(gl::abi::IGraphicsCaptureSession2, 0x2C39AE40, 0x7D2E, 0x5044, 0x80, 0x4E, 0x8B, 0x67, 0x99, 0xD4, 0xCF, 0x9E)
__CRT_UUID_DECL(gl::abi::IGraphicsCaptureSession3, 0xF2CDD966, 0x22AE, 0x5EA1, 0x95, 0x96, 0x3A, 0x28, 0x93, 0x44, 0xC3, 0xBE)
__CRT_UUID_DECL(gl::abi::IGraphicsCaptureSessionStatics, 0x2224A540, 0x5974, 0x49AA, 0xB2, 0x32, 0x08, 0x82, 0x53, 0x6F, 0x4C, 0xB5)
__CRT_UUID_DECL(gl::abi::IDirect3D11CaptureFramePool, 0x24EB6D22, 0x1975, 0x422E, 0x82, 0xE7, 0x78, 0x0D, 0xBD, 0x8D, 0xDF, 0x24)
__CRT_UUID_DECL(gl::abi::IDirect3D11CaptureFramePoolStatics2, 0x589B103F, 0x6BBC, 0x5DF5, 0xA9, 0x91, 0x02, 0xE2, 0x8B, 0x3B, 0x66, 0xD5)
__CRT_UUID_DECL(gl::abi::IClosable, 0x30D5A829, 0x7FA4, 0x4026, 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E)
#endif

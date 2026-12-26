#include "online.h"
#include <initguid.h>
#include <windows.h>
#include <netlistmgr.h>
#include <wrl/client.h>
#include <cstdlib>

namespace gl {

bool online() {
  if (std::getenv("LOBBYTAPES_OFFLINE")) return false;  // for the tests
  Microsoft::WRL::ComPtr<INetworkListManager> net;
  VARIANT_BOOL yes = VARIANT_TRUE;
  if (FAILED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&net))) || FAILED(net->IsConnectedToInternet(&yes))) return true;
  return yes != VARIANT_FALSE;
}

}  // namespace gl

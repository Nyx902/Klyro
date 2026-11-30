#include "klyro/core/UiaAdapter.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <objbase.h>
#include <oleauto.h>

#include <UIAutomation.h>
#include <comdef.h>
#include <dwmapi.h>
#include <wrl/client.h>

#include <winrt/base.h>

#include <chrono>
#include <filesystem>
#include <set>
#include <sstream>
#include <string>

namespace klyro::core {
namespace {

using Microsoft::WRL::ComPtr;

struct ScopedComInit {
  bool initialized{false};
  ScopedComInit() {
    const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) {
      initialized = true;
    }
  }
  ~ScopedComInit() {
    if (initialized) {
      ::CoUninitialize();
    }
  }
};

std::string WideToUtf8(const wchar_t *wide) {
  if (!wide || *wide == L'\0')
    return {};
  return winrt::to_string(std::wstring_view(wide));
}

std::wstring Utf8ToWide(std::string_view utf8) {
  if (utf8.empty())
    return {};
  return std::wstring(winrt::to_hstring(utf8));
}

std::string BstrToUtf8(BSTR bstr) {
  if (!bstr)
    return {};
  const UINT len = ::SysStringLen(bstr);
  if (len == 0)
    return {};
  return winrt::to_string(std::wstring_view(bstr, len));
}

std::string ControlTypeIdToString(CONTROLTYPEID id) {
  switch (id) {
  case UIA_ButtonControlTypeId:
    return "Button";
  case UIA_CheckBoxControlTypeId:
    return "CheckBox";
  case UIA_ComboBoxControlTypeId:
    return "ComboBox";
  case UIA_DocumentControlTypeId:
    return "Document";
  case UIA_EditControlTypeId:
    return "Edit";
  case UIA_HyperlinkControlTypeId:
    return "Hyperlink";
  case UIA_ListControlTypeId:
    return "List";
  case UIA_ListItemControlTypeId:
    return "ListItem";
  case UIA_MenuControlTypeId:
    return "Menu";
  case UIA_MenuItemControlTypeId:
    return "MenuItem";
  case UIA_PaneControlTypeId:
    return "Pane";
  case UIA_RadioButtonControlTypeId:
    return "RadioButton";
  case UIA_ScrollBarControlTypeId:
    return "ScrollBar";
  case UIA_TabControlTypeId:
    return "Tab";
  case UIA_TabItemControlTypeId:
    return "TabItem";
  case UIA_TextControlTypeId:
    return "Text";
  case UIA_ToolBarControlTypeId:
    return "ToolBar";
  case UIA_TreeControlTypeId:
    return "Tree";
  case UIA_TreeItemControlTypeId:
    return "TreeItem";
  case UIA_WindowControlTypeId:
    return "Window";
  default:
    return "Control";
  }
}

RectPx RectFromUia(const RECT &r) noexcept {
  // Adaptive sanity clamp in case an atypical UWP/WinUI provider yields inverted bounds.
  const std::int32_t w = (r.right >= r.left) ? (r.right - r.left) : 0;
  const std::int32_t h = (r.bottom >= r.top) ? (r.bottom - r.top) : 0;
  return RectPx{
      .x = r.left,
      .y = r.top,
      .width = std::max<std::int32_t>(0, w),
      .height = std::max<std::int32_t>(0, h),
  };
}

bool IsNoiseWindowClass(HWND hwnd) noexcept {
  wchar_t cls[128]{};
  if (::GetClassNameW(hwnd, cls, 128) <= 0) {
    return false;
  }
  const std::wstring_view sv(cls);
  return sv == L"#32768" || sv == L"tooltips_class32" || sv == L"SysShadow" ||
         sv == L"MSCTFIME UI" || sv == L"IME" || sv == L"Shell_TrayWnd" ||
         sv == L"Progman" || sv == L"WorkerW";
}

bool IsSomInteractiveControlType(std::string_view controlType) noexcept {
  return controlType == "Button" || controlType == "Edit" ||
         controlType == "Document" || controlType == "CheckBox" ||
         controlType == "RadioButton" || controlType == "ComboBox" ||
         controlType == "Hyperlink" || controlType == "ListItem" ||
         controlType == "MenuItem" || controlType == "TabItem" ||
         controlType == "TreeItem";
}

std::string ExtractRuntimeId(IUIAutomationElement *elem) {
  if (!elem) return {};
  SAFEARRAY *psa = nullptr;
  if (FAILED(elem->GetRuntimeId(&psa)) || !psa) {
    return {};
  }
  std::string out;
  LONG lb = 0;
  LONG ub = -1;
  if (SUCCEEDED(::SafeArrayGetLBound(psa, 1, &lb)) &&
      SUCCEEDED(::SafeArrayGetUBound(psa, 1, &ub)) && ub >= lb) {
    int *data = nullptr;
    if (SUCCEEDED(::SafeArrayAccessData(psa, reinterpret_cast<void **>(&data))) && data) {
      for (LONG i = 0; i <= (ub - lb); ++i) {
        if (i > 0) out.push_back('.');
        out += std::to_string(data[i]);
      }
      ::SafeArrayUnaccessData(psa);
    }
  }
  ::SafeArrayDestroy(psa);
  return out;
}

std::string QueryProcessName(DWORD pid) {
  HANDLE hProc = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!hProc) {
    return {};
  }
  wchar_t buf[MAX_PATH]{};
  DWORD size = MAX_PATH;
  std::string name;
  if (::QueryFullProcessImageNameW(hProc, 0, buf, &size)) {
    name = WideToUtf8(std::filesystem::path(buf).filename().c_str());
  }
  ::CloseHandle(hProc);
  return name;
}

bool CreateUiaClient(ComPtr<IUIAutomation> &outUia) {
  const HRESULT hr =
      ::CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&outUia));
  return SUCCEEDED(hr) && outUia != nullptr;
}

bool FindTargetElement(IUIAutomation *uia, IUIAutomationElement *root,
                       std::string_view automationId,
                       std::string_view fallbackName,
                       ComPtr<IUIAutomationElement> &outElem) {
  if (!automationId.empty()) {
    VARIANT var{};
    var.vt = VT_BSTR;
    const std::wstring wideId = Utf8ToWide(automationId);
    var.bstrVal = ::SysAllocString(wideId.c_str());
    ComPtr<IUIAutomationCondition> cond;
    if (SUCCEEDED(uia->CreatePropertyCondition(UIA_AutomationIdPropertyId, var,
                                               &cond)) &&
        cond) {
      root->FindFirst(TreeScope_Descendants, cond.Get(), &outElem);
    }
    ::VariantClear(&var);
    if (outElem) {
      return true;
    }
  }

  if (!fallbackName.empty()) {
    VARIANT var{};
    var.vt = VT_BSTR;
    const std::wstring wideName = Utf8ToWide(fallbackName);
    var.bstrVal = ::SysAllocString(wideName.c_str());
    ComPtr<IUIAutomationCondition> cond;
    if (SUCCEEDED(
            uia->CreatePropertyCondition(UIA_NamePropertyId, var, &cond)) &&
        cond) {
      root->FindFirst(TreeScope_Descendants, cond.Get(), &outElem);
    }
    ::VariantClear(&var);
    if (outElem) {
      return true;
    }
  }

  return false;
}

struct EnumContext {
  std::uint32_t excludePid{0};
  std::size_t maxWindows{40};
  HWND foregroundHwnd{nullptr};
  std::vector<WindowInfo> results;
};

BOOL CALLBACK EnumWindowsCallback(HWND hwnd, LPARAM lParam) {
  auto *ctx = reinterpret_cast<EnumContext *>(lParam);
  if (!ctx || ctx->results.size() >= ctx->maxWindows) {
    return FALSE;
  }
  if (!::IsWindowVisible(hwnd) || ::IsIconic(hwnd) || IsNoiseWindowClass(hwnd)) {
    return TRUE;
  }

  DWORD cloaked = 0;
  if (SUCCEEDED(::DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked,
                                        sizeof(cloaked))) &&
      cloaked != 0) {
    return TRUE;
  }

  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  if (pid == 0 || (ctx->excludePid != 0 && pid == ctx->excludePid)) {
    return TRUE;
  }

  const int titleLen = ::GetWindowTextLengthW(hwnd);
  if (titleLen <= 0) {
    return TRUE;
  }
  std::wstring titleW(static_cast<std::size_t>(titleLen) + 1, L'\0');
  const int copied = ::GetWindowTextW(hwnd, titleW.data(), titleLen + 1);
  if (copied <= 0) {
    return TRUE;
  }
  titleW.resize(static_cast<std::size_t>(copied));

  RECT rc{};
  if (!::GetWindowRect(hwnd, &rc) || (rc.right - rc.left) < 40 ||
      (rc.bottom - rc.top) < 30) {
    return TRUE;
  }

  const UINT dpi = ::GetDpiForWindow(hwnd);

  WindowInfo info{};
  info.hwnd = reinterpret_cast<std::uint64_t>(hwnd);
  info.pid = static_cast<std::uint32_t>(pid);
  info.title = WideToUtf8(titleW.c_str());
  info.processName = QueryProcessName(pid);
  info.rectPx = RectFromUia(rc);
  info.dpi = (dpi >= 96u) ? dpi : 96u;
  info.isForeground = (hwnd == ctx->foregroundHwnd);
  ctx->results.push_back(std::move(info));
  return TRUE;
}

void WalkTreeRecursive(IUIAutomationTreeWalker *walker,
                       IUIAutomationElement *elem, std::int32_t depth,
                       std::int32_t maxDepth, std::size_t maxNodes,
                       std::chrono::steady_clock::time_point deadline,
                       UiaInspectResult &out) {
  if (!elem || depth > maxDepth) {
    return;
  }
  if (out.nodes.size() >= maxNodes ||
      std::chrono::steady_clock::now() >= deadline) {
    out.truncated = true;
    return;
  }

  UiaElementNode node{};
  node.depth = depth;

  BSTR autoId = nullptr;
  if (SUCCEEDED(elem->get_CurrentAutomationId(&autoId))) {
    node.automationId = BstrToUtf8(autoId);
    ::SysFreeString(autoId);
  }

  BOOL isPwd = FALSE;
  if (SUCCEEDED(elem->get_CurrentIsPassword(&isPwd))) {
    node.isPassword = (isPwd != FALSE);
  }

  BSTR name = nullptr;
  if (SUCCEEDED(elem->get_CurrentName(&name))) {
    node.name = node.isPassword ? "[REDACTED_PASSWORD]" : BstrToUtf8(name);
    ::SysFreeString(name);
  }

  CONTROLTYPEID ctype = 0;
  if (SUCCEEDED(elem->get_CurrentControlType(&ctype))) {
    node.controlType = ControlTypeIdToString(ctype);
  }

  RECT rc{};
  if (SUCCEEDED(elem->get_CurrentBoundingRectangle(&rc))) {
    node.boundingRectPx = RectFromUia(rc);
  }

  BOOL enabled = FALSE;
  if (SUCCEEDED(elem->get_CurrentIsEnabled(&enabled))) {
    node.isEnabled = (enabled != FALSE);
  }

  BOOL offscreen = FALSE;
  if (SUCCEEDED(elem->get_CurrentIsOffscreen(&offscreen))) {
    node.isOffscreen = (offscreen != FALSE);
  }

  node.runtimeId = ExtractRuntimeId(elem);

  ComPtr<IUnknown> unkPat;
  if (SUCCEEDED(elem->GetCurrentPattern(UIA_SelectionItemPatternId, &unkPat)) && unkPat) {
    ComPtr<IUIAutomationSelectionItemPattern> sel;
    if (SUCCEEDED(unkPat.As(&sel)) && sel) {
      BOOL selected = FALSE;
      if (SUCCEEDED(sel->get_CurrentIsSelected(&selected))) {
        node.isSelected = (selected != FALSE);
      }
    }
  }
  unkPat.Reset();
  if (SUCCEEDED(elem->GetCurrentPattern(UIA_ExpandCollapsePatternId, &unkPat)) && unkPat) {
    ComPtr<IUIAutomationExpandCollapsePattern> ec;
    if (SUCCEEDED(unkPat.As(&ec)) && ec) {
      ExpandCollapseState state = ExpandCollapseState_LeafNode;
      if (SUCCEEDED(ec->get_CurrentExpandCollapseState(&state))) {
        node.isExpanded = (state == ExpandCollapseState_Expanded ||
                           state == ExpandCollapseState_PartiallyExpanded);
      }
    }
  }
  unkPat.Reset();
  if (SUCCEEDED(elem->GetCurrentPattern(UIA_TogglePatternId, &unkPat)) && unkPat) {
    ComPtr<IUIAutomationTogglePattern> tog;
    if (SUCCEEDED(unkPat.As(&tog)) && tog) {
      ToggleState tstate = ToggleState_Indeterminate;
      if (SUCCEEDED(tog->get_CurrentToggleState(&tstate))) {
        if (tstate == ToggleState_On) node.toggleChecked = true;
        else if (tstate == ToggleState_Off) node.toggleChecked = false;
      }
    }
  }
  unkPat.Reset();
  if (!node.isPassword &&
      SUCCEEDED(elem->GetCurrentPattern(UIA_ValuePatternId, &unkPat)) && unkPat) {
    ComPtr<IUIAutomationValuePattern> vp;
    if (SUCCEEDED(unkPat.As(&vp)) && vp) {
      BSTR valBstr = nullptr;
      if (SUCCEEDED(vp->get_CurrentValue(&valBstr)) && valBstr) {
        std::string val = BstrToUtf8(valBstr);
        ::SysFreeString(valBstr);
        if (val.size() > 80) val.resize(80);
        node.valuePreview = std::move(val);
      }
    }
  }

  if (node.isEnabled && !node.isOffscreen && node.boundingRectPx.width >= 4 &&
      node.boundingRectPx.height >= 4 && IsSomInteractiveControlType(node.controlType)) {
    int nextId = 1;
    for (const UiaElementNode &prev : out.nodes) {
      if (prev.somId >= nextId) nextId = prev.somId + 1;
    }
    node.somId = nextId;
  }

  out.nodes.push_back(std::move(node));

  if (depth == maxDepth) {
    return;
  }

  ComPtr<IUIAutomationElement> child;
  if (FAILED(walker->GetFirstChildElement(elem, &child)) || !child) {
    return;
  }

  while (child) {
    if (out.nodes.size() >= maxNodes ||
        std::chrono::steady_clock::now() >= deadline) {
      out.truncated = true;
      break;
    }
    WalkTreeRecursive(walker, child.Get(), depth + 1, maxDepth, maxNodes,
                      deadline, out);

    ComPtr<IUIAutomationElement> next;
    if (FAILED(walker->GetNextSiblingElement(child.Get(), &next))) {
      break;
    }
    child = std::move(next);
  }
}

} // namespace

std::vector<WindowInfo> EnumerateEligibleWindows(std::uint32_t excludePid,
                                                 std::size_t maxWindows) {
  EnumContext ctx{};
  ctx.excludePid = excludePid;
  ctx.maxWindows = maxWindows;
  ctx.foregroundHwnd = ::GetForegroundWindow();
  ::EnumWindows(&EnumWindowsCallback, reinterpret_cast<LPARAM>(&ctx));
  return ctx.results;
}

UiaInspectResult InspectWindowUia(std::uint64_t hwndValue,
                                  std::int32_t maxDepth, std::size_t maxNodes,
                                  std::uint32_t timeoutMs) {
  UiaInspectResult out{};
  out.hwnd = hwndValue;

  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd)) {
    out.errorCategory = "WINDOW_NOT_FOUND";
    out.errorDetail = "Target HWND is no longer valid.";
    return out;
  }

  const UINT dpi = ::GetDpiForWindow(hwnd);
  out.dpi = (dpi >= 96u) ? dpi : 96u;

  wchar_t titleBuf[256]{};
  const int titleLen = ::GetWindowTextW(hwnd, titleBuf, 256);
  if (titleLen > 0) {
    out.windowTitle = WideToUtf8(titleBuf);
  }

  ScopedComInit com;
  ComPtr<IUIAutomation> uia;
  if (!CreateUiaClient(uia)) {
    out.errorCategory = "UIA_INIT_FAILED";
    out.errorDetail = "Could not create COM IUIAutomation instance.";
    return out;
  }

  ComPtr<IUIAutomationElement> root;
  if (FAILED(uia->ElementFromHandle(hwnd, &root)) || !root) {
    out.errorCategory = "UIA_PROVIDER_UNAVAILABLE";
    out.errorDetail =
        "Target window did not expose a UI Automation root element.";
    return out;
  }

  ComPtr<IUIAutomationTreeWalker> walker;
  if (FAILED(uia->get_ControlViewWalker(&walker)) || !walker) {
    out.errorCategory = "UIA_WALKER_FAILED";
    out.errorDetail = "Could not acquire UIA ControlViewWalker.";
    return out;
  }

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  WalkTreeRecursive(walker.Get(), root.Get(), 0, maxDepth, maxNodes, deadline,
                    out);
  out.ok = true;
  return out;
}

UiaActionReceipt InvokeControlUia(std::uint64_t hwndValue,
                                  std::string_view automationId,
                                  std::string_view fallbackName) {
  UiaActionReceipt receipt{};
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd)) {
    receipt.errorCategory = "WINDOW_NOT_FOUND";
    receipt.errorDetail = "Target HWND is invalid.";
    return receipt;
  }

  ScopedComInit com;
  ComPtr<IUIAutomation> uia;
  if (!CreateUiaClient(uia)) {
    receipt.errorCategory = "UIA_INIT_FAILED";
    receipt.errorDetail = "Could not create IUIAutomation.";
    return receipt;
  }

  ComPtr<IUIAutomationElement> root;
  if (FAILED(uia->ElementFromHandle(hwnd, &root)) || !root) {
    receipt.errorCategory = "UIA_PROVIDER_UNAVAILABLE";
    receipt.errorDetail = "Target window did not expose UIA.";
    return receipt;
  }

  ComPtr<IUIAutomationElement> elem;
  if (!FindTargetElement(uia.Get(), root.Get(), automationId, fallbackName,
                         elem)) {
    receipt.errorCategory = "CONTROL_NOT_FOUND";
    receipt.errorDetail = "No matching UIA control found in target window.";
    return receipt;
  }

  BOOL enabled = FALSE;
  elem->get_CurrentIsEnabled(&enabled);
  if (!enabled) {
    receipt.errorCategory = "CONTROL_DISABLED";
    receipt.errorDetail = "Target control is disabled.";
    return receipt;
  }

  BSTR name = nullptr;
  if (SUCCEEDED(elem->get_CurrentName(&name))) {
    receipt.controlName = BstrToUtf8(name);
    ::SysFreeString(name);
  }
  RECT rc{};
  if (SUCCEEDED(elem->get_CurrentBoundingRectangle(&rc))) {
    receipt.boundingRectPx = RectFromUia(rc);
  }

  ComPtr<IUIAutomationInvokePattern> invokePat;
  if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_InvokePatternId,
                                          IID_PPV_ARGS(&invokePat))) &&
      invokePat) {
    if (SUCCEEDED(invokePat->Invoke())) {
      receipt.ok = true;
      receipt.verified = true;
      receipt.methodUsed = "uia.InvokePattern";
      return receipt;
    }
  }

  ComPtr<IUIAutomationTogglePattern> togglePat;
  if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TogglePatternId,
                                          IID_PPV_ARGS(&togglePat))) &&
      togglePat) {
    if (SUCCEEDED(togglePat->Toggle())) {
      receipt.ok = true;
      receipt.verified = true;
      receipt.methodUsed = "uia.TogglePattern";
      return receipt;
    }
  }

  receipt.errorCategory = "UNSUPPORTED_PATTERN";
  receipt.errorDetail =
      "Control supports neither InvokePattern nor TogglePattern.";
  return receipt;
}

UiaActionReceipt SetControlValueUia(std::uint64_t hwndValue,
                                    std::string_view automationId,
                                    std::string_view valueUtf8) {
  UiaActionReceipt receipt{};
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd)) {
    receipt.errorCategory = "WINDOW_NOT_FOUND";
    receipt.errorDetail = "Target HWND is invalid.";
    return receipt;
  }

  ScopedComInit com;
  ComPtr<IUIAutomation> uia;
  if (!CreateUiaClient(uia)) {
    receipt.errorCategory = "UIA_INIT_FAILED";
    receipt.errorDetail = "Could not create IUIAutomation.";
    return receipt;
  }

  ComPtr<IUIAutomationElement> root;
  if (FAILED(uia->ElementFromHandle(hwnd, &root)) || !root) {
    receipt.errorCategory = "UIA_PROVIDER_UNAVAILABLE";
    receipt.errorDetail = "Target window did not expose UIA.";
    return receipt;
  }

  ComPtr<IUIAutomationElement> elem;
  if (!FindTargetElement(uia.Get(), root.Get(), automationId, "", elem)) {
    receipt.errorCategory = "CONTROL_NOT_FOUND";
    receipt.errorDetail = "Target control not found.";
    return receipt;
  }

  BOOL isPwd = FALSE;
  if (SUCCEEDED(elem->get_CurrentIsPassword(&isPwd)) && isPwd != FALSE) {
    receipt.errorCategory = "PASSWORD_FIELD_BLOCKED";
    receipt.errorDetail = "Refused automated write to a password input field.";
    return receipt;
  }

  BOOL enabled = FALSE;
  elem->get_CurrentIsEnabled(&enabled);
  if (!enabled) {
    receipt.errorCategory = "CONTROL_DISABLED";
    receipt.errorDetail = "Target control is disabled.";
    return receipt;
  }

  ComPtr<IUIAutomationValuePattern> valPat;
  if (FAILED(elem->GetCurrentPatternAs(UIA_ValuePatternId,
                                       IID_PPV_ARGS(&valPat))) ||
      !valPat) {
    receipt.errorCategory = "UNSUPPORTED_PATTERN";
    receipt.errorDetail = "Control does not expose ValuePattern.";
    return receipt;
  }

  const std::wstring wideVal = Utf8ToWide(valueUtf8);
  BSTR bstrVal = ::SysAllocString(wideVal.c_str());
  const HRESULT hrSet = valPat->SetValue(bstrVal);
  ::SysFreeString(bstrVal);
  if (FAILED(hrSet)) {
    receipt.errorCategory = "SET_VALUE_FAILED";
    receipt.errorDetail = "ValuePattern::SetValue failed.";
    return receipt;
  }

  // Postcondition verification: read back actual control value.
  BSTR readBack = nullptr;
  std::string actual;
  if (SUCCEEDED(valPat->get_CurrentValue(&readBack))) {
    actual = BstrToUtf8(readBack);
    ::SysFreeString(readBack);
  }

  receipt.ok = true;
  receipt.verified = (actual == valueUtf8);
  receipt.methodUsed = "uia.ValuePattern";
  if (!receipt.verified) {
    receipt.errorCategory = "POSTCONDITION_MISMATCH";
    receipt.errorDetail = "Read-back value did not match expected text.";
  }
  return receipt;
}

bool GetControlTextUia(std::uint64_t hwndValue, std::string_view automationId,
                       std::string &outText, std::string &outError) {
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd)) {
    outError = "WINDOW_NOT_FOUND";
    return false;
  }

  ScopedComInit com;
  ComPtr<IUIAutomation> uia;
  if (!CreateUiaClient(uia)) {
    outError = "UIA_INIT_FAILED";
    return false;
  }

  ComPtr<IUIAutomationElement> root;
  if (FAILED(uia->ElementFromHandle(hwnd, &root)) || !root) {
    outError = "UIA_PROVIDER_UNAVAILABLE";
    return false;
  }

  ComPtr<IUIAutomationElement> elem;
  if (!FindTargetElement(uia.Get(), root.Get(), automationId, "", elem)) {
    outError = "CONTROL_NOT_FOUND";
    return false;
  }

  BOOL isPwd = FALSE;
  if (SUCCEEDED(elem->get_CurrentIsPassword(&isPwd)) && isPwd != FALSE) {
    outError = "PASSWORD_FIELD_BLOCKED";
    return false;
  }

  ComPtr<IUIAutomationValuePattern> valPat;
  if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_ValuePatternId,
                                          IID_PPV_ARGS(&valPat))) &&
      valPat) {
    BSTR val = nullptr;
    if (SUCCEEDED(valPat->get_CurrentValue(&val))) {
      outText = BstrToUtf8(val);
      ::SysFreeString(val);
      return true;
    }
  }

  BSTR name = nullptr;
  if (SUCCEEDED(elem->get_CurrentName(&name))) {
    outText = BstrToUtf8(name);
    ::SysFreeString(name);
    return true;
  }

  outError = "TEXT_UNAVAILABLE";
  return false;
}

std::optional<UiaElementNode> FindDeepControlByNameUia(
    std::uint64_t hwndValue, const std::vector<std::string> &nameSubstrings,
    std::string_view requiredControlType, bool exactMatch, bool searchReverse) {
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd)) {
    return std::nullopt;
  }

  ScopedComInit com;
  ComPtr<IUIAutomation> uia;
  if (!CreateUiaClient(uia)) {
    return std::nullopt;
  }

  ComPtr<IUIAutomationElement> root;
  if (FAILED(uia->ElementFromHandle(hwnd, &root)) || !root) {
    return std::nullopt;
  }

  ComPtr<IUIAutomationCondition> cond;
  if (requiredControlType == "Edit") {
    VARIANT v{};
    v.vt = VT_I4;
    v.lVal = UIA_EditControlTypeId;
    uia->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &cond);
  } else if (requiredControlType == "Button") {
    VARIANT v{};
    v.vt = VT_I4;
    v.lVal = UIA_ButtonControlTypeId;
    uia->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &cond);
  } else {
    uia->CreateTrueCondition(&cond);
  }
  if (!cond) {
    return std::nullopt;
  }

  ComPtr<IUIAutomationElementArray> matches;
  if (FAILED(root->FindAll(TreeScope_Descendants, cond.Get(), &matches)) ||
      !matches) {
    return std::nullopt;
  }

  auto toLowerAscii = [](std::string_view s) {
    std::string out(s);
    for (char &c : out) {
      if (static_cast<unsigned char>(c) < 128 && c >= 'A' && c <= 'Z') {
        c = static_cast<char>(c - 'A' + 'a');
      }
    }
    return out;
  };

  int count = 0;
  matches->get_Length(&count);
  const int limit = (count > 3500) ? 3500 : count;

  for (int step = 0; step < limit; ++step) {
    const int i = searchReverse ? (count - 1 - step) : step;
    if (i < 0 || i >= count)
      continue;
    ComPtr<IUIAutomationElement> el;
    if (FAILED(matches->GetElement(i, &el)) || !el)
      continue;

    BOOL isPwd = FALSE;
    if (SUCCEEDED(el->get_CurrentIsPassword(&isPwd)) && isPwd != FALSE)
      continue;
    BOOL isOff = FALSE;
    if (SUCCEEDED(el->get_CurrentIsOffscreen(&isOff)) && isOff != FALSE)
      continue;
    BOOL isEnabled = TRUE;
    if (SUCCEEDED(el->get_CurrentIsEnabled(&isEnabled)) && isEnabled == FALSE)
      continue;

    RECT rc{};
    if (FAILED(el->get_CurrentBoundingRectangle(&rc)))
      continue;
    const RectPx bounds = RectFromUia(rc);
    if (bounds.width <= 4 || bounds.height <= 4)
      continue;

    BSTR bName = nullptr;
    std::string nameUtf8;
    if (SUCCEEDED(el->get_CurrentName(&bName)) && bName) {
      nameUtf8 = BstrToUtf8(bName);
      ::SysFreeString(bName);
    }

    bool matched = nameSubstrings.empty();
    if (!matched && !nameUtf8.empty()) {
      const std::string lowerName = toLowerAscii(nameUtf8);
      for (const auto &sub : nameSubstrings) {
        const std::string lowerSub = toLowerAscii(sub);
        if (exactMatch ? (lowerName == lowerSub)
                       : (lowerName.find(lowerSub) != std::string::npos)) {
          matched = true;
          break;
        }
      }
    }
    if (!matched)
      continue;

    CONTROLTYPEID ctId = 0;
    el->get_CurrentControlType(&ctId);

    UiaElementNode node{};
    node.name = std::move(nameUtf8);
    node.controlType = ControlTypeIdToString(ctId);
    node.boundingRectPx = bounds;
    node.isEnabled = true;
    node.isOffscreen = false;
    node.isPassword = false;
    return node;
  }

  return std::nullopt;
}

std::optional<UiaElementNode> FindControlInWindowRegionUia(
    std::uint64_t hwndValue, std::int32_t relLeftPx, std::int32_t relTopPx,
    std::int32_t relRightPx, std::int32_t relBottomPx,
    std::int32_t minWidthPx, std::int32_t minHeightPx,
    std::int32_t maxHeightPx, std::string_view requiredControlType) {
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd)) {
    return std::nullopt;
  }

  RECT winRc{};
  if (!::GetWindowRect(hwnd, &winRc)) {
    return std::nullopt;
  }

  ScopedComInit com;
  ComPtr<IUIAutomation> uia;
  if (!CreateUiaClient(uia)) {
    return std::nullopt;
  }

  ComPtr<IUIAutomationElement> root;
  if (FAILED(uia->ElementFromHandle(hwnd, &root)) || !root) {
    return std::nullopt;
  }

  ComPtr<IUIAutomationCondition> cond;
  if (requiredControlType == "Button") {
    VARIANT v{};
    v.vt = VT_I4;
    v.lVal = UIA_ButtonControlTypeId;
    uia->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &cond);
  } else {
    uia->CreateTrueCondition(&cond);
  }
  if (!cond) {
    return std::nullopt;
  }

  ComPtr<IUIAutomationElementArray> matches;
  if (FAILED(root->FindAll(TreeScope_Descendants, cond.Get(), &matches)) ||
      !matches) {
    return std::nullopt;
  }

  int count = 0;
  matches->get_Length(&count);
  const int limit = (count > 2500) ? 2500 : count;

  for (int i = 0; i < limit; ++i) {
    ComPtr<IUIAutomationElement> el;
    if (FAILED(matches->GetElement(i, &el)) || !el)
      continue;

    BOOL isOff = FALSE;
    if (SUCCEEDED(el->get_CurrentIsOffscreen(&isOff)) && isOff != FALSE)
      continue;
    BOOL isEnabled = TRUE;
    if (SUCCEEDED(el->get_CurrentIsEnabled(&isEnabled)) && isEnabled == FALSE)
      continue;

    RECT rc{};
    if (FAILED(el->get_CurrentBoundingRectangle(&rc)))
      continue;
    const RectPx bounds = RectFromUia(rc);
    if (bounds.width < minWidthPx || bounds.height < minHeightPx ||
        bounds.height > maxHeightPx) {
      continue;
    }

    const std::int32_t rx = bounds.x - winRc.left;
    const std::int32_t ry = bounds.y - winRc.top;
    if (rx < relLeftPx || rx > relRightPx || ry < relTopPx || ry > relBottomPx) {
      continue;
    }

    BSTR bName = nullptr;
    std::string nameUtf8;
    if (SUCCEEDED(el->get_CurrentName(&bName)) && bName) {
      nameUtf8 = BstrToUtf8(bName);
      ::SysFreeString(bName);
    }

    CONTROLTYPEID ctId = 0;
    el->get_CurrentControlType(&ctId);

    UiaElementNode node{};
    node.name = std::move(nameUtf8);
    node.controlType = ControlTypeIdToString(ctId);
    node.boundingRectPx = bounds;
    node.isEnabled = true;
    node.isOffscreen = false;
    node.isPassword = false;
    return node;
  }

  return std::nullopt;
}

std::vector<SomAnnotateItem> BuildSomOverlayItems(const UiaInspectResult &inspect) {
  std::vector<SomAnnotateItem> items;
  for (const UiaElementNode &n : inspect.nodes) {
    if (n.somId <= 0 || n.boundingRectPx.width < 4 || n.boundingRectPx.height < 4) {
      continue;
    }
    SomAnnotateItem item{};
    item.id = n.somId;
    item.screenRectPx = n.boundingRectPx;
    item.label = n.name.empty() ? n.controlType : n.name;
    items.push_back(std::move(item));
  }
  return items;
}

std::string ComputeUiaTreeFingerprint(const UiaInspectResult &inspect) {
  // FNV-1a 64-bit hash over normalized node signatures excluding volatile HWND/session IDs.
  std::uint64_t hash = 14695981039346656037ULL;
  auto mixBytes = [&hash](std::string_view s) {
    for (unsigned char c : s) {
      hash ^= c;
      hash *= 1099511628211ULL;
    }
    hash ^= 0xff;
    hash *= 1099511628211ULL;
  };
  mixBytes(inspect.windowTitle);
  for (const UiaElementNode &n : inspect.nodes) {
    if (n.isOffscreen) continue;
    mixBytes(n.controlType);
    mixBytes(n.name);
    mixBytes(n.automationId);
    mixBytes(n.isEnabled ? "1" : "0");
    mixBytes(n.isSelected ? "1" : "0");
    mixBytes(n.isExpanded ? "1" : "0");
    if (n.toggleChecked.has_value()) {
      mixBytes(*n.toggleChecked ? "T" : "F");
    }
  }
  char buf[32]{};
  std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
  return std::string(buf);
}

std::string DiffUiaInspectTrees(const UiaInspectResult &before, const UiaInspectResult &after) {
  auto makeSig = [](const UiaElementNode &n) -> std::string {
    return n.controlType + "|" + n.name + "|" + n.automationId + "|" +
           (n.isEnabled ? "en" : "dis") + (n.isSelected ? "|sel" : "") +
           (n.isExpanded ? "|exp" : "") +
           (n.valuePreview.empty() ? "" : ("|" + n.valuePreview));
  };
  std::set<std::string> beforeSet;
  for (const auto &n : before.nodes) {
    if (!n.isOffscreen) beforeSet.insert(makeSig(n));
  }
  std::set<std::string> afterSet;
  for (const auto &n : after.nodes) {
    if (!n.isOffscreen) afterSet.insert(makeSig(n));
  }

  std::ostringstream oss;
  int addedCount = 0;
  for (const auto &s : afterSet) {
    if (!beforeSet.count(s)) {
      if (addedCount < 8) oss << "+ " << s << "\n";
      ++addedCount;
    }
  }
  int removedCount = 0;
  for (const auto &s : beforeSet) {
    if (!afterSet.count(s)) {
      if (removedCount < 6) oss << "- " << s << "\n";
      ++removedCount;
    }
  }
  if (addedCount == 0 && removedCount == 0) {
    return "No visible UIA state delta.";
  }
  return oss.str();
}

bool IsElementStillValidUia(std::uint64_t hwndValue, const UiaElementNode &node) {
  const UiaInspectResult fresh = InspectWindowUia(hwndValue, 5, 160, 1200);
  if (!fresh.ok) return false;
  for (const UiaElementNode &cur : fresh.nodes) {
    if (cur.isOffscreen || !cur.isEnabled) continue;
    if (!node.runtimeId.empty() && cur.runtimeId == node.runtimeId) {
      return true;
    }
    if (!node.automationId.empty() && cur.automationId == node.automationId &&
        cur.controlType == node.controlType) {
      return true;
    }
    if (!node.name.empty() && cur.name == node.name &&
        cur.controlType == node.controlType &&
        std::abs(cur.boundingRectPx.x - node.boundingRectPx.x) <= 24 &&
        std::abs(cur.boundingRectPx.y - node.boundingRectPx.y) <= 24) {
      return true;
    }
  }
  return false;
}

UiaActionReceipt SetWindowStateUia(std::uint64_t hwndValue, std::string_view stateName) {
  UiaActionReceipt r{};
  r.methodUsed = "SetWindowStateUia";
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd)) {
    r.errorCategory = "WINDOW_NOT_FOUND";
    r.errorDetail = "Target HWND is invalid.";
    return r;
  }

  std::string lower(stateName);
  for (char &ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

  if (lower == "focus") {
    if (::IsIconic(hwnd)) ::ShowWindow(hwnd, SW_RESTORE);
    ::SetForegroundWindow(hwnd);
    r.ok = true;
    r.verified = (::GetForegroundWindow() == hwnd);
  } else if (lower == "minimize") {
    ::ShowWindow(hwnd, SW_MINIMIZE);
    r.ok = true;
    r.verified = (::IsIconic(hwnd) != FALSE);
  } else if (lower == "maximize") {
    ::ShowWindow(hwnd, SW_MAXIMIZE);
    r.ok = true;
    r.verified = (::IsZoomed(hwnd) != FALSE);
  } else if (lower == "restore") {
    ::ShowWindow(hwnd, SW_RESTORE);
    r.ok = true;
    r.verified = (!::IsIconic(hwnd));
  } else if (lower == "topmost") {
    r.ok = (::SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE) != FALSE);
    r.verified = r.ok;
  } else if (lower == "untopmost") {
    r.ok = (::SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE) != FALSE);
    r.verified = r.ok;
  } else if (lower == "close") {
    r.ok = (::PostMessageW(hwnd, WM_CLOSE, 0, 0) != FALSE);
    r.verified = r.ok;
  } else {
    r.errorCategory = "INVALID_STATE";
    r.errorDetail = "Unsupported window state: " + lower;
  }
  return r;
}

} // namespace klyro::core

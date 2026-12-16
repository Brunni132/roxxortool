#include "Precompiled.h"
#include "Desktop.h"
#include "StatusWindow.h"

#include <objectarray.h>
#include <servprov.h>
#include <shellapi.h>
#include <wrl/client.h>

namespace {
	using Microsoft::WRL::ComPtr;

	struct __declspec(uuid("C2F03A33-21F5-47FA-B4BB-156362A2F239")) ImmersiveShell;
	struct __declspec(uuid("C5E0CDCA-7B6E-41B2-9FC4-D93975CC467B")) DesktopService;
	struct __declspec(uuid("3F07F4BE-B107-441A-AF0F-39D82529072C")) Desktop11;
	struct __declspec(uuid("FF72FFDD-BE7E-43FC-9C03-AD81681E88E4")) Desktop10;

	// Shared prefix of the undocumented IVirtualDesktopManagerInternal interfaces.
	struct DesktopManager : IUnknown {
		virtual HRESULT STDMETHODCALLTYPE GetCount(UINT*) = 0;
		virtual HRESULT STDMETHODCALLTYPE MoveViewToDesktop(IUnknown*, IUnknown*) = 0;
		virtual HRESULT STDMETHODCALLTYPE CanViewMoveDesktops(IUnknown*, BOOL*) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetCurrentDesktop(IUnknown**) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetDesktops(IObjectArray**) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetAdjacentDesktop(IUnknown*, UINT, IUnknown**) = 0;
		virtual HRESULT STDMETHODCALLTYPE SwitchDesktop(IUnknown*) = 0;
	};

	struct __declspec(uuid("53F5CA0B-158F-4124-900C-057158060B27")) Manager11;
	struct __declspec(uuid("A3175F2D-239C-4BD2-8AA0-EEBA8B0B138E")) Manager11Legacy;
	struct __declspec(uuid("F31574D6-B682-4CDC-BD56-1827860ABEC6")) Manager10;

	void switchDesktop(int index, int direction) {
		struct Apartment {
			HRESULT result = CoInitialize(nullptr);
			~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
		} apartment;
		if (FAILED(apartment.result) && apartment.result != RPC_E_CHANGED_MODE) return;

		ComPtr<IServiceProvider> shell;
		if (FAILED(CoCreateInstance(__uuidof(ImmersiveShell), nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&shell)))) return;

		ComPtr<DesktopManager> manager;
		auto query = [&](REFIID iid) {
			return SUCCEEDED(shell->QueryService(__uuidof(DesktopService), iid,
				reinterpret_cast<void**>(manager.ReleaseAndGetAddressOf())));
		};
		bool win11 = query(__uuidof(Manager11)) || query(__uuidof(Manager11Legacy));
		if (!win11 && !query(__uuidof(Manager10))) return;

		ComPtr<IUnknown> target;
		if (direction) {
			ComPtr<IUnknown> current;
			if (FAILED(manager->GetCurrentDesktop(&current))) return;
			if (FAILED(manager->GetAdjacentDesktop(current.Get(), direction < 0 ? 3 : 4, &target))) {
				return StatusWindow::showMessage(direction < 0 ? "First desktop reached" : "Last desktop reached", 1000);
			}
		} else {
			ComPtr<IObjectArray> desktops;
			if (FAILED(manager->GetDesktops(&desktops))) return;
			REFIID iid = win11 ? __uuidof(Desktop11) : __uuidof(Desktop10);
			if (FAILED(desktops->GetAt(index, iid, reinterpret_cast<void**>(target.GetAddressOf())))) return;
		}
		if (target) manager->SwitchDesktop(target.Get());
	}
}

void Desktop::ShowStartMenu() {
	HWND hwnd = FindWindow("Shell_TrayWnd", NULL);
	PostMessage(hwnd, WM_SYSCOMMAND, SC_TASKLIST, 0); // Doesn't wait for Explorer, which may be busy
}

void Desktop::FocusTaskBar(function<void()> andRun) {
	HWND hwnd = FindWindowW(L"Shell_TrayWnd", nullptr);
	if (hwnd) {
		SetForegroundWindow(hwnd);

		if (andRun) TaskManager::RunLaterOnSameThread(andRun);
	}
}

void Desktop::ShowTaskView() {
	TaskManager::RunLater([] {
		ShellExecuteW(nullptr, L"open", L"shell:::{3080F90E-D7AD-11D9-BD98-0000947B0257}",
			nullptr, nullptr, SW_SHOWNORMAL);
	});
}

// The switch runs on the worker thread: it is slow, and Windows refuses outgoing COM calls while a keyboard hook is being processed
void Desktop::SwitchToDesktop(int index) {
	if (index >= 0) TaskManager::RunLater([index] { switchDesktop(index, 0); });
}

void Desktop::SwitchToAdjacentDesktop(int direction) {
	if (direction == -1 || direction == 1) TaskManager::RunLater([direction] { switchDesktop(0, direction); });
}

void Desktop::ToggleDarkTheme(bool appsOnly) {
	const char* key = "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
	DWORD light = 1, size = sizeof(light);
	RegGetValueA(HKEY_CURRENT_USER, key, "AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
	light = !light;
	RegSetKeyValueA(HKEY_CURRENT_USER, key, "AppsUseLightTheme", REG_DWORD, &light, sizeof(light));
	if (!appsOnly) RegSetKeyValueA(HKEY_CURRENT_USER, key, "SystemUsesLightTheme", REG_DWORD, &light, sizeof(light));

	if (StatusWindow::verboseStatusMessages) {
		StatusWindow::showMessage(light ? "Toggled light theme" : "Toggled dark theme", 2000);
	}
	// Tells running apps and the taskbar to refresh
	SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>("ImmersiveColorSet"), SMTO_ABORTIFHUNG, 1000, NULL);
}

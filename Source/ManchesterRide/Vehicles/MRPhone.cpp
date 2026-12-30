#include "Vehicles/MRPhone.h"
#include "CoreMinimal.h"
#include "Async/Async.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SWindow.h"
#include "GenericPlatform/GenericWindow.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <bluetoothapis.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
	FString CompanionPath()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(),TEXT("Binaries/Win64/MRWeb/RideBrowser.exe"));
	}
#if PLATFORM_WINDOWS
	FProcHandle Browser;
	uint32 BrowserId=0;
	double BrowserStarted=0;
	double Seconds() { return FPlatformTime::Seconds(); }
	/** The browser's own window: right title, and owned by the process this game started. */
	HWND BrowserWindow()
	{
		HWND At=nullptr;
		while ((At=::FindWindowExW(nullptr,At,nullptr,TEXT("Manchester Ride Web")))!=nullptr)
		{
			DWORD Owner=0;
			::GetWindowThreadProcessId(At,&Owner);
			if (BrowserId && Owner==BrowserId) return At;
		}
		return nullptr;
	}
#endif
}

bool MRPhone::BrowserAvailable()
{
#if PLATFORM_WINDOWS
	return FPaths::FileExists(CompanionPath());
#else
	return false;
#endif
}

bool MRPhone::OpenBrowser(UWorld* World)
{
#if PLATFORM_WINDOWS
	if (!BrowserAvailable() || !World || !World->GetGameViewport()) return false;
	const auto Viewport=World->GetGameViewport()->GetWindow();
	if (!Viewport || !Viewport->GetNativeWindow()) return false;
	const auto Window=reinterpret_cast<UPTRINT>(Viewport->GetNativeWindow()->GetOSWindowHandle());
	if (!Window) return false;
	// Exclusive full screen minimises the game as soon as another window takes the keyboard.
	if (UGameUserSettings* Video=GEngine?GEngine->GetGameUserSettings():nullptr; Video && Viewport->GetWindowMode()==EWindowMode::Fullscreen)
	{
		Video->SetFullscreenMode(EWindowMode::WindowedFullscreen);
		Video->ApplyResolutionSettings(false);
	}
	if (Browser.IsValid())
	{
		if (FPlatformProcess::IsProcRunning(Browser))
		{
		const HWND Shown=BrowserWindow();
		if (!Shown) return Seconds()-BrowserStarted<20; // still starting
		::AllowSetForegroundWindow(BrowserId);
		::PostMessageW(Shown,::RegisterWindowMessageW(TEXT("ManchesterRide.Browser.Show")),0,0);
		BrowserStarted=Seconds();
		return true;
		}
		FPlatformProcess::CloseProc(Browser);
	}
	const FString Args=FString::Printf(TEXT("%llu %u"),static_cast<uint64>(Window),FPlatformProcess::GetCurrentProcessId());
	const FString App=CompanionPath();
	Browser=FPlatformProcess::CreateProc(*App,*Args,true,false,false,&BrowserId,0,*FPaths::GetPath(App),nullptr);
	BrowserStarted=Seconds();
	return Browser.IsValid();
#else
	return false;
#endif
}

void MRPhone::HideBrowser()
{
#if PLATFORM_WINDOWS
	if (const HWND Shown=BrowserWindow(); Shown && ::IsWindowVisible(Shown)) ::PostMessageW(Shown,::RegisterWindowMessageW(TEXT("ManchesterRide.Browser.Hide")),0,0);
#endif
}

bool MRPhone::BrowserShown()
{
#if PLATFORM_WINDOWS
	if (!Browser.IsValid() || !FPlatformProcess::IsProcRunning(Browser)) return false;
	const HWND Shown=BrowserWindow();
	return (Shown && ::IsWindowVisible(Shown)) || Seconds()-BrowserStarted<(Shown?1:20); // give it time to appear
#else
	return false;
#endif
}

void MRPhone::OpenSettings()
{
#if PLATFORM_WINDOWS
	FPlatformProcess::LaunchURL(TEXT("ms-settings:bluetooth"), nullptr, nullptr);
#endif
}

bool MRPhone::MediaKey(bool Skip)
{
#if PLATFORM_WINDOWS
	INPUT Keys[2]{};
	Keys[0].type=Keys[1].type=INPUT_KEYBOARD;
	Keys[0].ki.wVk=Keys[1].ki.wVk=Skip?VK_MEDIA_NEXT_TRACK:VK_MEDIA_PLAY_PAUSE;
	Keys[1].ki.dwFlags=KEYEVENTF_KEYUP;
	return ::SendInput(2,Keys,sizeof(INPUT))==2;
#else
	return false;
#endif
}

bool MRPhone::Connected()
{
#if PLATFORM_WINDOWS
	// Only query existing classic Bluetooth connections. Pairing stays in Windows.
	static TAtomic<bool> Found(false);
	static TAtomic<bool> Pending(false);
	static double Next = 0;
	const double Now = FPlatformTime::Seconds();
	if (Now >= Next && !Pending.Exchange(true))
	{
		Next = Now + 4;
		Async(EAsyncExecution::ThreadPool, [] {
			BLUETOOTH_DEVICE_SEARCH_PARAMS Search = {};
			Search.dwSize = sizeof(Search);
			Search.fReturnConnected = 1;
			BLUETOOTH_DEVICE_INFO Info = {};
			Info.dwSize = sizeof(Info);
			bool Phone = false;
			if (auto Handle = BluetoothFindFirstDevice(&Search, &Info))
			{
				do {
					if (Info.fConnected && (Info.ulClassofDevice & 0x1f00) == 0x0200) { Phone = true; break; }
				} while (BluetoothFindNextDevice(Handle, &Info));
				BluetoothFindDeviceClose(Handle);
			}
			Found.Store(Phone);
			Pending.Store(false);
		});
	}
	return Found.Load();
#else
	return false;
#endif
}

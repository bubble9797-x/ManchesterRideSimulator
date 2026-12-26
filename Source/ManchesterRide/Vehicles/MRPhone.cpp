#include "Vehicles/MRPhone.h"
#include "CoreMinimal.h"
#include "Async/Async.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SWindow.h"
#include "GenericPlatform/GenericWindow.h"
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
	static FProcHandle Existing;
	if (Existing.IsValid())
	{
		if (FPlatformProcess::IsProcRunning(Existing)) return false;
		FPlatformProcess::CloseProc(Existing);
	}
	const FString Args=FString::Printf(TEXT("%llu %u"),static_cast<uint64>(Window),FPlatformProcess::GetCurrentProcessId());
	const FString App=CompanionPath();
	Existing=FPlatformProcess::CreateProc(*App,*Args,true,false,false,nullptr,0,*FPaths::GetPath(App),nullptr);
	return Existing.IsValid();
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

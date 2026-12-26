#pragma once
class UWorld;
namespace MRPhone
{
	void OpenSettings();
	bool BrowserAvailable();
	bool OpenBrowser(UWorld* World);
	bool MediaKey(bool Skip);
	bool Connected();
}

#pragma once
class UWorld;
namespace MRPhone
{
	void OpenSettings();
	bool BrowserAvailable();
	/** Shows the browser on the phone screen, starting it the first time. Its tabs stay open while it is hidden. */
	bool OpenBrowser(UWorld* World);
	void HideBrowser();
	bool BrowserShown();
	bool MediaKey(bool Skip);
	bool Connected();
}

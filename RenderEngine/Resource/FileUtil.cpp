#include "Resource/FileUtil.h"

std::wstring GetExecutableDirectory()
{
	wchar_t exePath[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	PathRemoveFileSpecW(exePath);
	return exePath;
}

bool ResolveAssetPath(const std::wstring& filename, std::wstring& result)
{
	std::filesystem::path exePath = GetExecutableDirectory();
	std::filesystem::path fullPath = exePath / filename;
	if (std::filesystem::exists(fullPath))
	{	
		result = fullPath.wstring();
		return true;
	}
	return false;
}
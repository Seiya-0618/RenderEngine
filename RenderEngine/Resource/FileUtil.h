#pragma once

#include <string>
#include <Shlwapi.h>
#include <filesystem>
#include "Windows.h"

#pragma comment( lib, "Shlwapi.lib")

std::wstring GetExecutableDirectory();
bool ResolveAssetPath(const std::wstring& filename, std::wstring& result);
#pragma once

#include <string>
#include <vector>

namespace ESRDS1600
{

bool FileExists(const std::string& path);
bool ReadWholeFile(const std::string& path, std::string& text);
// The file is as it was when this fails. Without any text there will be no file.
bool WriteWholeFile(const std::string& path, const std::string& text);
unsigned long long FileStamp(const std::string& path);

std::string DirectoryOf(const std::string& path);
std::string FileName(const std::string& path);
std::string StemOf(const std::string& path);
std::string FullPath(const std::string& path);
bool SamePath(const std::string& left, const std::string& right);

std::string Lower(std::string text);
std::string Capitals(std::string text);
std::string Trim(const std::string& text);

// The folder EuroScope keeps its user files in. "UK\Data\..." style paths hang off it.
std::string EuroScopeDataDirectory();

// EuroScope writes "\..\Data\x" relative to the folder of the profile and "UK\Data\x"
// relative to its own data folder. Returns the first candidate that exists, or the best
// guess when none does, so that the caller can name the missing file.
std::string ResolveReference(const std::string& profileDirectory, const std::string& reference);

// Profiles often name a sector file from an earlier AIRAC cycle that an updater has already
// replaced. Given ...\UK_2026_10.sct this finds the newest ...\UK_*.sct beside it.
std::string NewestSectorLike(const std::string& missing);

// The folders where the UK controller pack may have its sector files: near the profile, in
// EuroScope's data folder and in the user's documents. Not all of them exist.
std::vector<std::string> PackSectorFolders(const std::string& profile);

// The profile on EuroScope's command line, and the one it last recorded in the registry.
std::string CommandLineProfile();
std::string RegistryProfile();

} // namespace ESRDS1600

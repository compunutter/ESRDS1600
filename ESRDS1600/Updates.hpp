#pragma once

#include <memory>
#include <string>

namespace ESRDS1600
{

extern const char* const VERSION;		// of this plugin. The .rc file has it as well
extern const char* const RELEASES;		// the page with the latest release

// Asks GitHub which version is the latest, on a thread of its own so that EuroScope never
// waits for it. Nothing is downloaded, and nothing sent but the request.
class UpdateCheck
{
public:
	void Start();		// nothing if it is still busy with the last one

	// True once for each Start, when there is an answer: a version such as "0.5.0", or
	// nothing if GitHub did not say.
	bool Finished(std::string& version);

	static std::string VersionIn(const std::string& address);	// ".../tag/v0.5.0"
	static bool IsNewer(const std::string& version, const std::string& than);

private:
	struct Answer;
	std::shared_ptr<Answer> m_Answer;
};

} // namespace ESRDS1600

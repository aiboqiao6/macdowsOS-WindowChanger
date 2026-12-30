#pragma once
#include "session.h"

namespace styler {
void PrepareInlineProfiles();
// BeforeShow callers fill display metadata only after successful preparation.
void DescribeInline(Candidate &candidate);
Candidate InspectInline(HWND window, AttachTiming timing = AttachTiming::Visible);
std::vector<Candidate> EnumerateInline();
} // namespace styler

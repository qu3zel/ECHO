// ECHO — automated end-to-end self-test suite.
#pragma once
#include "common.h"

namespace echo {

// Runs all self-tests and writes `selftest_report.txt` into `reportDir`.
int RunSelfTest(const std::wstring& reportDir);

} // namespace echo

#pragma once

// First-run crash-reporting consent prompt for the Phase 50
// LinuxClient shell (PHASES.md Phase 58: "Phase 17 reporting wired
// with user consent prompt and local-only default").
//
// The shell has no window yet, so the prompt is a terminal prompt
// on stderr/stdin, shown only when all of these hold: no explicit
// --crash-reporting choice, no --no-prompt, an interactive
// terminal, and the Phase 58 helper says no choice is recorded yet
// (crashReportingConsentNeedsPrompt()). A recorded choice or a
// valid RBX_CRASH_REPORTING override is never re-asked, and a
// malformed consent record fails closed to off without a prompt
// papering over it.
//
// What the user is consenting to is only a local file: the Phase 17
// reporter writes <xdg state>/RobloxPlayer/crash.log (owner-only)
// and stderr, and no upload path exists in this code. The prompt
// says so, names the path, and offers off. An unanswered prompt
// (EOF, or three unrecognised answers) persists nothing -- the
// documented local-only default applies for that run and the
// question is asked again next launch, rather than recording a
// consent nobody gave.

#include "ShellOptions.h"

#include <iosfwd>
#include <string>

namespace RBX
{
namespace LinuxClient
{

enum ConsentOutcome
{
    /// Explicit/prompted local-only choice, recorded.
    kConsentRecordedLocalOnly,
    /// Explicit/prompted off choice, recorded.
    kConsentRecordedOff,
    /// Choice was already recorded or overridden; nothing asked.
    kConsentAlreadyDecided,
    /// --no-prompt or non-interactive: default/recorded applies,
    /// nothing new persisted.
    kConsentNotAsked,
    /// Prompt shown but not answered: nothing persisted.
    kConsentUnanswered,
    /// User chose local-only but recording it failed; the default
    /// is also local-only, so installing still matches the choice.
    kConsentRecordFailedLocalOnly,
    /// User chose off but recording it failed; the shell must not
    /// install the reporter this run, or it would override the
    /// choice the user just made.
    kConsentRecordFailedOff
};

struct ConsentDecision
{
    ConsentDecision() : outcome(kConsentNotAsked), installReporter(true) {}

    ConsentOutcome outcome;
    /// Whether main() may call installClientCrashReporter(). The
    /// helper itself still honours a recorded/env off, so true
    /// here never forces reporting on a user who turned it off;
    /// false is only for "off was chosen just now but could not be
    /// recorded", where the helper cannot see the choice yet.
    bool installReporter;
    /// One line for stderr explaining what was decided and why.
    std::string message;
};

/// Resolve consent for this run, prompting on `in`/`err` when
/// needed and `interactive` is true. Streams and the interactive
/// flag are parameters (main() passes std::cin/std::cerr and the
/// isatty() result) so the prompt logic is testable without a tty.
ConsentDecision resolveCrashConsent(const ShellOptions& options,
                                    bool interactive,
                                    std::istream& in,
                                    std::ostream& err);

} // namespace LinuxClient
} // namespace RBX

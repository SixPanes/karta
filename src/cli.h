#pragma once

#include <QStringList>

namespace Cli {

// Returns true if a CLI subcommand handled the invocation (and sets exitCode).
// Returns false if the GUI should launch, optionally setting fileToOpen.
bool handle(int argc, char *argv[], int *exitCode, QString *fileToOpen);

} // namespace Cli

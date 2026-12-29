#pragma once

// Writes where the program failed to its error output, which the launcher
// keeps in f1.log. The program ends as it would without this.
namespace crash {
void report_failures();
}

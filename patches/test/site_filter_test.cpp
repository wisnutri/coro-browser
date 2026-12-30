// Tests the site filter. Usage: site_filter_test LIST, where LIST is the value
// that the launcher passes to the browser.
#include <cstdio>
#include "services/network/site_filter.h"

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const network::SiteFilter filter(argv[1]);
  const network::SiteFilter empty(""), odd(",+,,");
  struct { const char* host; bool page, inside; } cases[] = {
      {"google.com", true, true},
      {"accounts.google.com", true, true},
      {"accounts.youtube.com", true, true},
      {"accounts.google.co.id", true, true},
      {"gemini.google.com", true, true},
      {"mail.google.com.", true, true},
      {"doc-0s-docs.googleusercontent.com", true, true},
      {"claude.ai", true, true},
      {"platform.claude.com", true, true},
      {"console.anthropic.com", true, true},
      {"www.gstatic.com", false, true},
      {"fonts.googleapis.com", false, true},
      {"challenges.cloudflare.com", false, true},
      {"www.claudeusercontent.com", false, true},
      // Look-alikes and everything else.
      {"notgoogle.com", false, false},
      {"google.com.evil.example", false, false},
      {"evil-claude.ai", false, false},
      {"claude.ai.evil.example", false, false},
      {"evilgstatic.com", false, false},
      {"cloudflare.com", false, false},
      {"evil.cloudflare.com", false, false},
      {"example.com", false, false},
      {"com", false, false},
      {"127.0.0.1", false, false},
      {"localhost", false, false},
      {"", false, false},
      {".", false, false},
  };
  int failed = 0, count = 0;
  for (const auto& c : cases) {
    const bool ok = filter.Allows(c.host, true) == c.page &&
                    filter.Allows(c.host, false) == c.inside &&
                    !empty.Allows(c.host, true) && !empty.Allows(c.host, false) &&
                    !odd.Allows(c.host, true) && !odd.Allows(c.host, false);
    ++count;
    if (!ok) { ++failed; std::printf("FAILED: \"%s\"\n", c.host); }
  }
  std::printf("%d hosts, %d failed\n", count, failed);
  return failed != 0;
}

Put these two single-header libraries here (both are MIT licensed; keep their licence files):

  third_party/httplib.h              from https://github.com/yhirose/cpp-httplib
                                     (file "httplib.h" in the repository root, at a release tag)
  third_party/nlohmann/json.hpp      from https://github.com/nlohmann/json/releases
                                     (release asset "json.hpp", e.g. version 3.11.3)

Optionally copy their LICENSE files into third_party/LICENSES/.
Mention both libraries in your report (the course's plagiarism policy asks you to cite sources).
Without these two files the DSA core and its unit tests still build; the HTTP server does not.

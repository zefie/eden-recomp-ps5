// ui_files_test IMAGE_OR_FOLDER OUT: makes the changed menu files
#include <cstdio>
#include "ui_files.h"
int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::string why = eden::MakeUiFiles(argv[1], argv[2]);
  std::printf("%s\n", why.empty() ? "ok" : why.c_str());
  return why.empty() ? 0 : 1;
}

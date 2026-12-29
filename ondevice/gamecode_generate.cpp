#include "gamecode_build.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>

#include <rex/kernel/title_runtime.h>

#include "codegen/manifest.h"
#include "codegen/project_recompiler.h"
#include "codegen/tool_runtime.h"

// The project's manifest, with what the analysis cannot find by itself (make-embedded.sh)
extern "C" const char eden_manifest[], eden_manifest_end[];

namespace eden {

namespace {

std::string Read(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::ostringstream text;
  text << file.rdbuf();
  return std::move(text).str();
}

/** The text with the generated headers it includes in their place. The others are in the prelude. */
std::string Expand(const std::string& text, const std::map<std::string, std::string>& headers, std::string& seen) {
  std::string out;
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    if (line.starts_with("#pragma once") || line.starts_with("#include <")) continue;
    if (line.starts_with("#include \"")) {
      const std::string name = line.substr(10, line.find('"', 10) - 10);
      const auto header = headers.find(name);
      if (header == headers.end() || seen.find("|" + name + "|") != seen.npos) continue;
      seen += "|" + name + "|";
      out += Expand(header->second, headers, seen);
      continue;
    }
    out += line;
    out += '\n';
  }
  return out;
}

}  // namespace

static std::string Generate(const std::filesystem::path& package, const std::filesystem::path& work, unsigned threads,
                         std::vector<GameSource>& sources, const GameMusic& music) {
  std::error_code error;
  std::filesystem::remove_all(work, error);
  std::filesystem::create_directories(work, error);
  std::string text(eden_manifest, eden_manifest_end);
  const std::string root = "game_root = \"game\"", file = "file_path = \"game/default.xex\"";
  const auto at = text.find(root), entry = text.find(file);
  if (at == text.npos || entry == text.npos) return "the built in manifest is not as expected";
  text.replace(entry, file.size(), "file_path = \"default.xex\"");
  text.replace(at, root.size(), "game_root = \"" + package.string() + "\"");
  {
    std::ofstream out(work / "eden_manifest.toml", std::ios::binary);
    out << text;
    if (!out.flush()) return "cannot write to " + work.string();
  }
  {
    rex::codegen::ToolApp tools("eden-build", work / "tool");
    if (music) {
      // Only for the wait, so nothing here may stop the conversion
      try {
        if (auto title = tools.Open(package)) {
          if (StageLoops loops; ReadStageLoops(title->GetRuntime().GetFileSystem(), loops)) music(std::move(loops));
        }
      } catch (const std::exception&) {
      }
    }
    auto manifest = rex::codegen::ManifestConfig::Load(work / "eden_manifest.toml");
    if (!manifest) return "the manifest cannot be read";
    rex::codegen::ProjectRecompiler recompiler(std::move(*manifest));
    rex::codegen::ProjectRecompilerOptions options;
    options.ignore_stamp = true;
    options.threads = threads;
    options.sdk_version = "eden";
    options.tools = &tools;
    if (auto result = recompiler.Run(options); !result) return "converting: " + result.error().message;
  }
  std::map<std::string, std::string> headers;
  std::vector<std::filesystem::path> files;
  for (std::filesystem::recursive_directory_iterator it(work / "generated", error), end; !error && it != end; it.increment(error)) {
    if (it->path().extension() == ".h") headers[it->path().filename().string()] = Read(it->path());
    if (it->path().extension() == ".cpp") files.push_back(it->path());
  }
  for (const auto& path : files) {
    std::string seen;
    sources.push_back({path.stem().string(), Expand(Read(path), headers, seen)});
  }
  std::filesystem::remove_all(work, error);
  if (sources.empty()) return "converting made no code";
  // The largest first, so that no thread is left with one at the end
  std::sort(sources.begin(), sources.end(), [](const GameSource& a, const GameSource& b) { return a.text.size() > b.text.size(); });
  return {};
}

std::string GenerateGame(const std::filesystem::path& package, const std::filesystem::path& work, unsigned threads,
                         std::vector<GameSource>& sources, const GameMusic& music) {
  try {
    return Generate(package, work, threads, sources, music);
  } catch (const std::exception& e) {
    return std::string("converting: ") + e.what();
  }
}

}  // namespace eden

#include <clang/Tooling/CompilationDatabase.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include "generator.h"

namespace fs = std::filesystem;

namespace cmg {
llvm::cl::opt<std::string> output{""};
} // namespace cmg

using namespace cmg;
using namespace clang;
using namespace tooling;

std::string readFile(const fs::path &path) {
  std::ifstream file{path};
  if (!file)
    return "";
  std::stringstream buffer;
  buffer << file.rdbuf();
  return std::move(buffer).str();
}

std::string
runGenerator(const fs::path &headerPath,
             std::vector<std::pair<std::string, std::string>> replacePaths,
             bool angleBrackets = false) {
  std::string includeFlag = "-I" + headerPath.parent_path().string();
  const char *argv[] = {"cmg-test", "--",         "-std=c++26",
                        "-x",       "c++-header", includeFlag.c_str(),
                        nullptr};
  int argc = static_cast<int>(std::size(argv)) - 1;
  std::string error_msg;
  auto compilations =
      FixedCompilationDatabase::loadFromCommandLine(argc, argv, error_msg);
  if (!compilations) {
    throw std::runtime_error("Failed to load compilation database: " +
                             error_msg);
  }
  std::vector sources = {headerPath.string()};
  ClangTool tool(*compilations, sources);
  CreateModuleActionFactory factory{
      "", "M", 1, std::move(replacePaths), angleBrackets, false};
  currSourceIdx = 0;
  if (tool.run(&factory) != 0)
    throw std::runtime_error("ClangTool failed to run");
  return factory.moduleContents[0];
}

void test(const fs::path &caseName) {
  auto caseDir = fs::path{TESTCASE_DIR} / caseName;
  EXPECT_EQ(runGenerator(caseDir / "header.h",
                         {{std::format("{}/", caseDir.generic_string()), ""}}),
            readFile(caseDir / "expected.cppm"));
}

TEST(CMGTest, TestEnum) { test("test_enum"); }

TEST(CMGTest, TestLeaks) { test("test_leaks"); }

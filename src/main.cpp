#include <clang/Tooling/CommonOptionsParser.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/Support/ThreadPool.h>

#include <fstream>
#include <future>
#include <ranges>

#include "generator.h"

namespace cmg {
static llvm::cl::OptionCategory toolCategory("cxx-module-generator");
static llvm::cl::opt<std::string> moduleName("name",
                                             llvm::cl::desc("Module name"),
                                             llvm::cl::cat(toolCategory));
llvm::cl::opt<std::string> output("o", llvm::cl::desc("Output directory"),
                                  llvm::cl::cat(toolCategory));
static llvm::cl::opt<unsigned> numJobs(
    "j", llvm::cl::desc("Number of parallel jobs (default: # CPUs)"),
    llvm::cl::init(0), llvm::cl::cat(toolCategory));
static llvm::cl::opt<std::string> nsFilter(
    "namespace", llvm::cl::desc("Filter symbol by namespace"),
    llvm::cl::cat(toolCategory));
static llvm::cl::opt<bool> ilHeader(
    "internal-linkage-as-header",
    llvm::cl::desc("Generate internal linkage header"),
    llvm::cl::cat(toolCategory));
}  // namespace cmg

using namespace cmg;
using namespace clang;
using namespace tooling;

int main(int argc, const char** argv) {
  output.setInitialValue(fs::current_path().generic_string());

  auto expectedParser = CommonOptionsParser::create(argc, argv, toolCategory);
  if (!expectedParser) {
    llvm::errs() << expectedParser.takeError();
    return 1;
  }

  CommonOptionsParser& op = expectedParser.get();
  const auto& sources = op.getSourcePathList();

  CreateModuleActionFactory factory{
      nsFilter, !moduleName.empty() ? moduleName.getValue() : "",
      sources.size(), ilHeader};

  llvm::DefaultThreadPool pool(llvm::hardware_concurrency(numJobs.getValue()));
  std::vector<std::shared_future<int>> futures;

  for (const auto& [i, source] : sources | std::views::enumerate) {
    futures.push_back(pool.async([&op, &factory, i, source] {
      currSourceIdx = i;
      ClangTool tool(op.getCompilations(), {source});
      return tool.run(&factory);
    }));
  }

  for (auto& future : futures)
    if (int code = future.get(); code != 0) return code;

  for (const auto& [source, content, ilContent] : std::views::zip(
           sources, factory.moduleContents, factory.ilHeaderContents)) {
    auto modulePath = output.getValue() / fs::path(source).stem() +=
        ".cppm";
    fs::create_directories(modulePath.parent_path());

    std::ofstream os{modulePath, std::ios::binary};
    os.exceptions(std::ios::failbit);
    os << content;

    if (ilHeader) {
      std::ofstream ilOs{fs::path(modulePath).replace_extension("hpp"),
                         std::ios::binary};
      ilOs.exceptions(std::ios::failbit);
      ilOs << ilContent;
    }
  }
}

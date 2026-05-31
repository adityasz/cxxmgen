#include <clang/Tooling/CommonOptionsParser.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/Support/ThreadPool.h>

#include <fstream>
#include <future>
#include <ranges>

#include "ModuleGenerator/ModuleGenerator.h"

namespace cxxmgen {
static llvm::cl::OptionCategory tool_category("cxx-module-generator");
static llvm::cl::opt<std::string>
    module_name("name", llvm::cl::desc("Module name"), llvm::cl::cat(tool_category));
llvm::cl::opt<std::string>
    output("o", llvm::cl::desc("Output directory"), llvm::cl::cat(tool_category));
static llvm::cl::opt<unsigned> num_jobs(
    "j",
    llvm::cl::desc("Number of parallel jobs (default: # CPUs)"),
    llvm::cl::init(0),
    llvm::cl::cat(tool_category)
);
static llvm::cl::opt<std::string> ns_filter(
    "namespace", llvm::cl::desc("Filter symbol by namespace"), llvm::cl::cat(tool_category)
);
static llvm::cl::opt<bool> create_il_header(
    "internal-linkage-as-header",
    llvm::cl::desc("Generate internal linkage header"),
    llvm::cl::cat(tool_category)
);
static llvm::cl::list<std::string> replace_paths(
    "replace-path",
    llvm::cl::desc("Replace a path component with another in #include paths"),
    llvm::cl::multi_val(2),
    llvm::cl::cat(tool_category)
);
static llvm::cl::opt<bool> use_angle_brackets(
    "angle-brackets",
    llvm::cl::desc("Use angle brackets instead of quotes in include paths"),
    llvm::cl::cat(tool_category)
);
}  // namespace cxxmgen

using namespace clang;
using namespace cxxmgen;
using namespace tooling;

int main(int argc, const char **argv)
{
	output.setInitialValue(fs::current_path().generic_string());

	auto parser = CommonOptionsParser::create(argc, argv, tool_category);
	if (!parser) {
		llvm::errs() << parser.takeError();
		return 1;
	}

	CommonOptionsParser &op      = parser.get();
	const auto          &sources = op.getSourcePathList();

	std::vector<std::pair<std::string, std::string>> replace_paths_vec;
	for (auto chunk : replace_paths | std::views::chunk(2))
		replace_paths_vec.emplace_back(chunk[0], chunk[1]);

	CMGActionFactory factory{
	    !module_name.empty() ? module_name.getValue() : "",
	    ns_filter.getValue(),
	    sources.size(),
	    replace_paths_vec,
	    use_angle_brackets,
	    create_il_header
	};

	llvm::DefaultThreadPool              pool(llvm::hardware_concurrency(num_jobs.getValue()));
	std::vector<std::shared_future<int>> futures;

	for (const auto &[i, source] : sources | std::views::enumerate) {
		futures.push_back(pool.async([&op, &factory, i, source] {
			curr_source_idx = i;
			ClangTool tool(op.getCompilations(), {source});
			return tool.run(&factory);
		}));
	}

	for (auto &future : futures)
		if (int code = future.get(); code != 0)
			return code;

	for (const auto &[source, content, il_header_content] :
	     std::views::zip(sources, factory.module_contents, factory.il_header_contents)) {
		auto module_path = output.getValue() / fs::path(source).stem() += ".cppm";
		fs::create_directories(module_path.parent_path());

		std::ofstream os{module_path, std::ios::binary};
		os.exceptions(std::ios::failbit);
		os << content;

		if (create_il_header) {
			std::ofstream ilOs{fs::path(module_path).replace_extension("hpp"), std::ios::binary};
			ilOs.exceptions(std::ios::failbit);
			ilOs << il_header_content;
		}
	}
}

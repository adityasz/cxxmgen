#ifdef BOOTSTRAP
#include <clang/Tooling/CommonOptionsParser.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/Support/CommandLine.h>
#include <llvm/Support/ThreadPool.h>
#include <llvm/Support/raw_ostream.h>
import std;
#else
import std;
import clang.Tooling;
import llvm.ADT;
import llvm.Support;
#endif

import ModuleGenerator;

template <unsigned N>
class llvm::cl::parser<llvm::SmallString<N>> : public basic_parser<SmallString<N>> {
public:
	parser(Option &O) : basic_parser<SmallString<N>>(O) {}

	bool parse(Option &, StringRef, StringRef Arg, SmallString<N> &Value)
	{
		Value = Arg;
		return false;
	}

	StringRef getValueName() const override { return "string"; }

	void anchor() override {}
};

static llvm::cl::OptionCategory   tool_category("cxxmgen");
static llvm::cl::opt<std::string> module_name(
    llvm::cl::Positional,
    llvm::cl::value_desc("NAME"),
    llvm::cl::desc("Module name"),
    llvm::cl::Required,
    llvm::cl::cat(tool_category)
);
static llvm::cl::opt<std::string> output_path(
    "o",
    llvm::cl::value_desc("PATH"),
    llvm::cl::desc("Place the module interface unit in file PATH"),
    llvm::cl::cat(tool_category)
);
static llvm::cl::opt<unsigned> num_jobs(
    "j",
    llvm::cl::value_desc("JOBS"),
    llvm::cl::desc("Number of parallel jobs (default: # CPUs)"),
    llvm::cl::init(0),
    llvm::cl::cat(tool_category)
);
static llvm::cl::opt<std::string> ns_filter(
    "namespace",
    llvm::cl::value_desc("NAME"),
    llvm::cl::desc("Filter declarations by namespace"),
    llvm::cl::cat(tool_category)
);
static llvm::cl::opt<std::string> il_header_path(
    "internal-linkage-as-header",
    llvm::cl::value_desc("PATH"),
    llvm::cl::desc("Header file containing declarations with internal linkage"),
    llvm::cl::cat(tool_category)
);
static llvm::cl::list<std::string> replace_paths(
    "replace-path",
    llvm::cl::value_desc("FROM> <TO"),
    llvm::cl::desc("Replace a path component with another in #include paths"),
    llvm::cl::multi_val(2),
    llvm::cl::cat(tool_category)
);
static llvm::cl::opt<bool> use_angle_brackets(
    "angle-brackets",
    llvm::cl::desc("Use angle brackets instead of quotes in include paths"),
    llvm::cl::cat(tool_category)
);
static llvm::cl::list<llvm::SmallString<128>> restrict_paths(
    "restrict",
    llvm::cl::ValueOptional,
    llvm::cl::value_desc("PATH"),
    llvm::cl::desc(
        "Restrict declarations to those whose file location starts with one of the given paths. "
        "If not provided, all declarations are considered."
    ),
    llvm::cl::cat(tool_category)
);

using namespace clang;
using namespace cxxmgen;
using namespace tooling;

int main(int argc, const char **argv)
{
	llvm::ExitOnError exit_on_err;

	auto        op      = exit_on_err(CommonOptionsParser::create(argc, argv, tool_category));
	const auto &sources = op.getSourcePathList();

	if (!output_path.getNumOccurrences())
		output_path = std::format("{}.cppm", module_name.getValue());

	if (restrict_paths.getNumOccurrences()) {
		for (auto it = restrict_paths.begin(); it != restrict_paths.end();) {
			if (it->empty()) {
				it = restrict_paths.erase(it);
			} else {
				if (auto ec = llvm::sys::fs::make_absolute(*it))
					exit_on_err(llvm::errorCodeToError(ec));
				llvm::sys::path::remove_dots(*it++, true);
			}
		}
	}

	auto generator = exit_on_err(
	    ModuleInterfaceGenerator::make(
	        std::span{sources},
	        replace_paths | std::views::chunk(2) | std::views::transform([](auto chunk) {
		        return std::pair<std::string_view, std::string_view>(chunk[0], chunk[1]);
	        }),
	        module_name,
	        ns_filter,
	        use_angle_brackets,
	        il_header_path.empty(),
	        restrict_paths.getNumOccurrences() ? std::optional{std::span{restrict_paths}}
	                                           : std::nullopt
	    )
	);

	llvm::DefaultThreadPool              pool(llvm::hardware_concurrency(num_jobs.getValue()));
	std::vector<std::shared_future<int>> futures;

	for (const auto &[i, source] : sources | std::views::enumerate) {
		futures.push_back(pool.async([&op, &generator, i, source] {
			curr_source_idx = i;
			ClangTool tool(op.getCompilations(), {source});
			return tool.run(&generator);
		}));
	}

	for (auto &future : futures) {
		if (int code = future.get(); code != 0)
			return code;
	}

	exit_on_err(generator.save_module(output_path, il_header_path.getValue()));
}

#include <clang/AST/Decl.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Tooling/CommonOptionsParser.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/Support/ThreadPool.h>

#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <ranges>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

using namespace clang;
using namespace tooling;
namespace fs = std::filesystem;

static llvm::cl::OptionCategory toolCategory("cxx-module-generator");
static llvm::cl::opt<std::string> moduleName("name",
                                             llvm::cl::desc("Module name"),
                                             llvm::cl::cat(toolCategory));
static llvm::cl::opt<std::string> output("o",
                                         llvm::cl::desc("Specify output path"),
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

class ModuleWrapper {
  const fs::path header_path;
  bool ilHeader;

  struct Ns {
    std::unordered_set<std::string> symbols;
    std::unordered_map<std::string, Ns> namespaces;

    Ns& operator[](const auto& name) { return namespaces[std::string(name)]; }

    Ns& getNs(const auto& nss) {
      std::reference_wrapper cur = *this;
      for (auto& ns : nss) cur = cur.get()[ns];
      return cur;
    }

    std::string toString(bool isExport = true) const {
      std::string content;
      for (const std::string& symbol : symbols) {
        content += (isExport ? "export " : "") + symbol + ";\n";
      }
      for (const auto& [name, ns] : namespaces) {
        content += "namespace " + name + " {\n";
        content += ns.toString(isExport);
        content += "}\n";
      }
      return content;
    }
  } topLevel, ilNs;

 public:
  ModuleWrapper(const fs::path& file, bool ilHeader)
      : header_path(file), ilHeader(ilHeader) {}

  void addSymbol(const NamedDecl* decl) {
    if (decl == nullptr || !decl->isFirstDecl()) return;

    auto qName = decl->getQualifiedNameAsString();
    std::deque<std::string_view> qNameSplit;
    for (const auto ns : std::views::split(qName, std::string_view("::"))) {
      if (std::string_view nsSv(ns.begin(), ns.end());
          nsSv != "(anonymous namespace)")
        qNameSplit.emplace_back(nsSv);
    }
    const auto qNameNs = qNameSplit | std::views::take(qNameSplit.size() - 1);

    if (decl->getLinkageInternal() == Linkage::Internal) {
      if (ilHeader) {
        auto& [symbols, _] = ilNs.getNs(qNameNs);
        std::string symbol;
        llvm::raw_string_ostream rso(symbol);
        decl->print(rso);
        symbols.emplace(symbol);
      } else {
        llvm::errs() << qName + " has internal linkage. Skipping.\n";
      }
    } else {
      auto& [symbols, _] = topLevel.getNs(qNameNs);
      std::stringstream symbol;
      std::ranges::copy(qNameNs,
                        std::ostream_iterator<std::string_view>(symbol, "::"));
      symbol << qNameSplit.back();
      symbols.emplace("using " + symbol.str());
    }
  }

  std::string toString(std::string_view module_name) const {
    std::string content;
    content += "module;\n#include \"" + header_path.generic_string() + "\"\n";
    content += std::format("export module {};\n", module_name);
    content += topLevel.toString();
    return content;
  }

  std::string ilToString() const {
    std::string content;
    content += ilNs.toString(false);
    return content;
  }
};

class FindAllSymbolsVisitor
    : public RecursiveASTVisitor<FindAllSymbolsVisitor> {
  ModuleWrapper& wrapper;
  std::string_view nsFilter;

 public:
  FindAllSymbolsVisitor(ModuleWrapper& wrapper, std::string_view nsFilter)
      : wrapper(wrapper), nsFilter(nsFilter) {}

  bool TraverseDecl(Decl* decl) {
    switch (decl->getKind()) {
      case Decl::TranslationUnit:
        return TraverseTranslationUnitDecl(
            static_cast<TranslationUnitDecl*>(decl));
      case Decl::Namespace:
        return TraverseNamespaceDecl(static_cast<NamespaceDecl*>(decl));
      default:
        break;
    }
    switch (decl->getKind()) {
#define ABSTRACT_DECL(DECL)
#define DECL(CLASS, BASE)                                          \
  case Decl::CLASS:                                                \
    if (!WalkUpFrom##CLASS##Decl(static_cast<CLASS##Decl*>(decl))) \
      return false;                                                \
    break;
#include "clang/AST/DeclNodes.inc"
    }
    return true;
  }

#define VISIT_DECL(TYPE)                                                      \
  bool Visit##TYPE##Decl(TYPE##Decl* decl) {                                  \
    if (!decl->isImplicit() &&                                                \
        decl->getQualifiedNameAsString().find(nsFilter) != std::string::npos) \
      wrapper.addSymbol(decl);                                                \
    return true;                                                              \
  }

  VISIT_DECL(Tag);
  VISIT_DECL(TypedefName);
  VISIT_DECL(Function);
  VISIT_DECL(Var);
  VISIT_DECL(Template);
#undef VISIT_DECL
};

class CreateModuleConsumer : public ASTConsumer {
  std::string moduleName;
  ModuleWrapper wrapper;
  FindAllSymbolsVisitor visitor;
  bool ilHeader;
  std::string& moduleContent;
  std::string& ilHeaderContent;

 public:
  CreateModuleConsumer(CompilerInstance&, const fs::path& path,
                       std::string_view nsFilter, bool ilHeader,
                       std::string& moduleContent, std::string& ilHeaderContent,
                       std::string moduleName)
      : moduleName(std::move(moduleName)),
        wrapper(fs::canonical(path), ilHeader),
        visitor(wrapper, nsFilter),
        ilHeader(ilHeader),
        moduleContent(moduleContent),
        ilHeaderContent(ilHeaderContent) {}

  ~CreateModuleConsumer() override {
    moduleContent = wrapper.toString(moduleName);
    if (ilHeader) {
      ilHeaderContent = wrapper.ilToString();
    }
  }

  void HandleTranslationUnit(ASTContext& ctx) override {
    visitor.TraverseDecl(ctx.getTranslationUnitDecl());
  }
};

class CreateModuleAction : public ASTFrontendAction {
  std::string_view nsFilter;
  bool ilHeader;
  std::string& moduleContent;
  std::string& ilHeaderContent;
  fs::path output_dir;
  std::string_view moduleName;

 public:
  CreateModuleAction(std::string_view nsFilter, bool ilHeader,
                     std::string& moduleContent, std::string& ilHeaderContent,
                     std::string_view output_dir, std::string_view moduleName)
      : nsFilter(nsFilter),
        ilHeader(ilHeader),
        moduleContent(moduleContent),
        ilHeaderContent(ilHeaderContent),
        output_dir(output_dir),
        moduleName(moduleName) {}

 protected:
  std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance& ci,
                                                 StringRef path) override {
    fs::path header_path{path.str()};
    auto modName = moduleName.size() ? moduleName : header_path.stem();
    return std::make_unique<CreateModuleConsumer>(
        ci, header_path, nsFilter, ilHeader, moduleContent, ilHeaderContent,
        modName.generic_string());
  }
};

static thread_local size_t currSourceIdx = 0;

class CreateModuleActionFactory : public FrontendActionFactory {
  std::string_view nsFilter;
  std::string moduleName;
  bool ilHeader;

 public:
  std::vector<std::string> moduleContents;
  std::vector<std::string> ilHeaderContents;

  CreateModuleActionFactory(std::string_view nsFilter,
                            std::string_view moduleName, size_t num_sources,
                            bool ilHeader)
      : nsFilter(nsFilter), moduleName(moduleName), ilHeader(ilHeader) {
    moduleContents.resize(num_sources);
    ilHeaderContents.resize(num_sources);
  }
  ~CreateModuleActionFactory() override {}
  std::unique_ptr<FrontendAction> create() override {
    return std::make_unique<CreateModuleAction>(
        nsFilter, ilHeader, moduleContents[currSourceIdx],
        ilHeaderContents[currSourceIdx], output.getValue(), moduleName);
  }
};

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

  for (auto& future : futures) {
    if (int code = future.get(); code != 0) return code;
  }

  for (const auto& [source, content, ilContent] : std::views::zip(
           sources, factory.moduleContents, factory.ilHeaderContents)) {
    auto modulePath = output.getValue() / fs::path(source).stem() += ".cppm";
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

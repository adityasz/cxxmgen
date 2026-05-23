#include "generator.h"

#include <clang/AST/ASTContext.h>
#include <llvm/Support/raw_ostream.h>

#include <deque>
#include <format>
#include <iterator>
#include <ranges>
#include <sstream>
#include <utility>

namespace cmg {
thread_local size_t currSourceIdx = 0;
}  // namespace cmg

using namespace cmg;
using namespace clang;
using namespace tooling;

std::string ModuleWrapper::Ns::toString() const {
  std::string content;
  for (const std::string& symbol : symbols)
    content += std::format("{};\n", symbol);
  for (const auto& [name, ns] : namespaces) {
    content += "namespace " + name + " {\n";
    content += ns.toString();
    content += "}\n";
  }
  return content;
}

ModuleWrapper::ModuleWrapper(
    fs::path file, std::string moduleName, DiagnosticsEngine& diags,
    std::vector<std::pair<std::string, std::string>> replacePaths,
    bool angleBrackets, bool ilHeader)
    : headerPath(std::move(file)),
      moduleName(std::move(moduleName)),
      diags(diags),
      replacePaths(std::move(replacePaths)),
      angleBrackets(angleBrackets),
      ilHeader(ilHeader) {}

void ModuleWrapper::addSymbol(const NamedDecl* decl) {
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

std::string ModuleWrapper::toString() const {
  std::string path = headerPath.generic_string();
  for (const auto& [from, to] : replacePaths) {
    if (!from.empty()) {
      if (size_t pos = path.find(from); pos != std::string::npos) {
        path.replace(pos, from.length(), to);
        break;
      }
    }
  }
  if (path.empty()) {
    diags.Report(
        diags.getCustomDiagID(DiagnosticsEngine::Error, "header path empty"));
    return {};
  }

  std::string content;
  content += "module;\n\n#include ";
  if (angleBrackets)
    content += std::format("<{}>", path);
  else
    content += std::format("\"{}\"", path);
  content += std::format("\n\nexport module {};\n\n", moduleName);
  content += "export {\n";
  content += topLevel.toString();
  content += "}\n";
  return content;
}

std::string ModuleWrapper::ilToString() const {
  std::string content;
  content += ilNs.toString();
  return content;
}

FindAllSymbolsVisitor::FindAllSymbolsVisitor(ModuleWrapper& wrapper,
                                             std::string_view nsFilter)
    : wrapper(wrapper), nsFilter(nsFilter) {}

bool FindAllSymbolsVisitor::TraverseDecl(Decl* decl) {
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

#define VISIT_DECL(TYPE)                                            \
  bool FindAllSymbolsVisitor::Visit##TYPE##Decl(TYPE##Decl* decl) { \
    if (!decl->isImplicit() &&                                      \
        decl->getQualifiedNameAsString().contains(nsFilter))        \
      wrapper.addSymbol(decl);                                      \
    return true;                                                    \
  }

VISIT_DECL(Tag)
VISIT_DECL(TypedefName)
VISIT_DECL(Function)
VISIT_DECL(Var)
VISIT_DECL(Template)
#undef VISIT_DECL

CreateModuleConsumer::CreateModuleConsumer(
    CompilerInstance& ci, const fs::path& path, std::string moduleName,
    std::string& moduleContent, std::string& ilHeaderContent,
    std::string_view nsFilter,
    std::vector<std::pair<std::string, std::string>> replacePaths,
    bool angleBrackets, bool ilHeader)
    : wrapper(path, std::move(moduleName), ci.getDiagnostics(),
              std::move(replacePaths), angleBrackets, ilHeader),
      visitor(wrapper, nsFilter),
      moduleContent(moduleContent),
      ilHeaderContent(ilHeaderContent),
      angleBrackets(angleBrackets),
      ilHeader(ilHeader) {}

CreateModuleConsumer::~CreateModuleConsumer() {
  moduleContent = wrapper.toString();
  if (ilHeader) {
    ilHeaderContent = wrapper.ilToString();
  }
}

void CreateModuleConsumer::HandleTranslationUnit(ASTContext& ctx) {
  visitor.TraverseDecl(ctx.getTranslationUnitDecl());
}

CreateModuleAction::CreateModuleAction(
    std::string_view moduleName, std::string_view output_dir,
    std::string& moduleContent, std::string& ilHeaderContent,
    std::string_view nsFilter,
    std::vector<std::pair<std::string, std::string>> replacePaths,
    bool angleBrackets, bool ilHeader)
    : moduleName(moduleName),
      output_dir(output_dir),
      moduleContent(moduleContent),
      ilHeaderContent(ilHeaderContent),
      nsFilter(nsFilter),
      replacePaths(std::move(replacePaths)),
      angleBrackets(angleBrackets),
      ilHeader(ilHeader) {}

std::unique_ptr<ASTConsumer> CreateModuleAction::CreateASTConsumer(
    CompilerInstance& ci, StringRef path) {
  fs::path header_path{path.str()};
  auto modName = !moduleName.empty() ? moduleName : header_path.stem();
  return std::make_unique<CreateModuleConsumer>(
      ci, header_path, modName.generic_string(), moduleContent, ilHeaderContent,
      nsFilter, replacePaths, angleBrackets, ilHeader);
}

CreateModuleActionFactory::CreateModuleActionFactory(
    std::string_view nsFilter, std::string_view moduleName, size_t num_sources,
    std::vector<std::pair<std::string, std::string>> replacePaths,
    bool angleBrackets, bool ilHeader)
    : nsFilter(nsFilter),
      moduleName(moduleName),
      replacePaths(std::move(replacePaths)),
      angleBrackets(angleBrackets),
      ilHeader(ilHeader) {
  moduleContents.resize(num_sources);
  ilHeaderContents.resize(num_sources);
}

CreateModuleActionFactory::~CreateModuleActionFactory() {}

std::unique_ptr<FrontendAction> CreateModuleActionFactory::create() {
  return std::make_unique<CreateModuleAction>(
      moduleName, output.getValue(), moduleContents[currSourceIdx],
      ilHeaderContents[currSourceIdx], nsFilter, replacePaths, angleBrackets,
      ilHeader);
}

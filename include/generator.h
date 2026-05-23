#pragma once

#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Decl.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendAction.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/ADT/StringRef.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cmg {

namespace fs = std::filesystem;

extern thread_local size_t currSourceIdx;

extern llvm::cl::opt<std::string> output;

class ModuleWrapper {
  const fs::path headerPath;
  std::string moduleName;
  clang::DiagnosticsEngine& diags;
  std::vector<std::pair<std::string, std::string>> replacePaths;
  bool angleBrackets;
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

    std::string toString(bool isExport = true) const;
  } topLevel, ilNs;

 public:
  ModuleWrapper(
      fs::path file, std::string moduleName, clang::DiagnosticsEngine& diags,
      std::vector<std::pair<std::string, std::string>> replacePaths = {},
      bool angleBrackets = false, bool ilHeader = false);

  void addSymbol(const clang::NamedDecl* decl);

  std::string toString() const;

  std::string ilToString() const;
};

class FindAllSymbolsVisitor
    : public clang::RecursiveASTVisitor<FindAllSymbolsVisitor> {
  ModuleWrapper& wrapper;
  std::string_view nsFilter;

 public:
  FindAllSymbolsVisitor(ModuleWrapper& wrapper, std::string_view nsFilter);

  bool TraverseDecl(clang::Decl* decl);

#define VISIT_DECL(TYPE) bool Visit##TYPE##Decl(clang::TYPE##Decl* decl);

  VISIT_DECL(Tag)
  VISIT_DECL(TypedefName)
  VISIT_DECL(Function)
  VISIT_DECL(Var)
  VISIT_DECL(Template)
#undef VISIT_DECL
};

class CreateModuleConsumer : public clang::ASTConsumer {
  ModuleWrapper wrapper;
  FindAllSymbolsVisitor visitor;
  std::string& moduleContent;
  std::string& ilHeaderContent;
  bool angleBrackets;
  bool ilHeader;

 public:
  CreateModuleConsumer(
      clang::CompilerInstance&, const fs::path& path, std::string moduleName,
      std::string& moduleContent, std::string& ilHeaderContent,
      std::string_view nsFilter,
      std::vector<std::pair<std::string, std::string>> replacePaths = {},
      bool angleBrackets = false, bool ilHeader = false);

  ~CreateModuleConsumer() override;

  void HandleTranslationUnit(clang::ASTContext& ctx) override;
};

class CreateModuleAction : public clang::ASTFrontendAction {
  std::string_view moduleName;
  fs::path output_dir;
  std::string& moduleContent;
  std::string& ilHeaderContent;
  std::string_view nsFilter;
  std::vector<std::pair<std::string, std::string>> replacePaths;
  bool angleBrackets;
  bool ilHeader;

 public:
  CreateModuleAction(
      std::string_view moduleName, std::string_view output_dir,
      std::string& moduleContent, std::string& ilHeaderContent,
      std::string_view nsFilter,
      std::vector<std::pair<std::string, std::string>> replacePaths = {},
      bool angleBrackets = false, bool ilHeader = false);

 protected:
  std::unique_ptr<clang::ASTConsumer> CreateASTConsumer(
      clang::CompilerInstance& ci, llvm::StringRef path) override;
};

class CreateModuleActionFactory : public clang::tooling::FrontendActionFactory {
  std::string_view nsFilter;
  std::string_view moduleName;
  std::vector<std::pair<std::string, std::string>> replacePaths;
  bool angleBrackets;
  bool ilHeader;

 public:
  std::vector<std::string> moduleContents;
  std::vector<std::string> ilHeaderContents;

  CreateModuleActionFactory(
      std::string_view nsFilter, std::string_view moduleName,
      size_t num_sources,
      std::vector<std::pair<std::string, std::string>> replacePaths = {},
      bool angleBrackets = false, bool ilHeader = false);
  ~CreateModuleActionFactory() override;
  std::unique_ptr<clang::FrontendAction> create() override;
};

}  // namespace cmg
